#include "ui_glfw.h"
#include "selection_x11.h"
#include "../system/given.h"
#include <algorithm>
#include <utility>

// see system/given.h. what's dragged from one window to another goes by messages between the two (xdnd): the other program says
// where the mouse is, and is told whether it can be dropped there. what it is gets asked for like what's in the clipboard. glfw
// says yes everywhere, and only has files. an app that brings its own glfw, without the patch in external/glfw_patch, has that

using namespace celosia;

static void take_from_glfw(GLFWwindow* window) {
    glfwSetDropCallback(window, [](GLFWwindow* window, int count, const char** paths) {
        const ui::meanwhile in((ui::t_state*)glfwGetWindowUserPointer(window));
        double x, y;
        glfwGetCursorPos(window, &x, &y);
        given::drag(t_vec2((float)x, (float)y), { .paths = std::vector<std::string>(paths, paths + count) });
        given::drop();
    });
}

#ifdef _WIN32
void celosia::given::take_drops() {
    if (GLFWwindow* const window = celosia_glfw::current_window())
        take_from_glfw(window);
}
given::t_offer celosia::given::in_clipboard() { return platform::on_screen() ? t_offer { .text = true } : offscreen; }
std::shared_ptr<given::t_contents> celosia::given::copied(const t_offer&) { return just(offscreen_file); }
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <sys/inotify.h>
#include <system_error>
#include <thread>
#include <unistd.h>

using celosia_glfw::x11::t_selection;

static constexpr float moment = 0.3f;   // seconds the ui waits for a list
static constexpr float patience = 10.f; // and another thread for what's in a file
static constexpr const char* pictures[] = { "image/png", "image/jpeg", "image/webp", "image/gif", "image/bmp" }; // the best first
static constexpr const char* lists[] = { "text/uri-list", "x-special/gnome-copied-files" };                     // of files

static bool has(const std::vector<std::string>& types, const char* type) { return std::find(types.begin(), types.end(), type) != types.end(); }

static std::vector<std::string> files_in(std::string_view list) { // of addresses, a line each
    std::vector<std::string> out;
    while (!list.empty()) {
        const size_t end = smaller(list.find_first_of("\r\n"), list.size());
        if (std::string path = platform::file_at(list.substr(0, end)); !path.empty())
            out.push_back(std::move(path));
        list.remove_prefix(smaller(end + 1, list.size()));
    }
    return out;
}

static std::string picture_in(const std::vector<std::string>& types) { // empty when there's none
    const auto it = std::find_if(std::begin(pictures), std::end(pictures), [&types](const char* type) { return has(types, type); });
    return it != std::end(pictures) ? *it : "";
}

static std::string name_of(const std::string& picture) { // one of those has none
    const std::string ending = picture.substr(picture.find('/') + 1);
    return "picture." + (ending == "jpeg" ? "jpg" : ending);
}

static std::shared_ptr<given::t_contents> later(std::function<std::string()> read) { // it can take a while, so another thread does it
    const auto out = std::make_shared<given::t_contents>();
    std::thread([out, read = std::move(read)] {
        const std::string bytes = read();
        out->files.emplace_back(bytes.begin(), bytes.end());
        out->there = true;
        ui::wake();
    }).detach();
    return out;
}

// the clipboard

static std::string copied_picture; // the type of the one that in_clipboard() found

given::t_offer celosia::given::in_clipboard() {
    if (!platform::on_screen())
        return offscreen;
    if (glfwGetPlatform() != GLFW_PLATFORM_X11 || celosia_glfw::x11::copied_it())
        return { .text = true };
    t_selection clipboard("CLIPBOARD");
    const std::vector<std::string> types = clipboard.types(moment);
    t_offer out = { .text = types.empty() || has(types, "UTF8_STRING") || has(types, "STRING") || has(types, "text/plain") }; // one that doesn't say can still have it
    for (const char* const list : lists)
        if (std::string addresses; out.paths.empty() && has(types, list) && clipboard.read(list, addresses, moment))
            out.paths = files_in(addresses);
    if (copied_picture = picture_in(types); !copied_picture.empty())
        out.names.push_back(name_of(copied_picture));
    return out;
}

std::shared_ptr<given::t_contents> celosia::given::copied(const t_offer&) {
    if (!platform::on_screen())
        return just(offscreen_file);
    return later([clipboard = std::make_shared<t_selection>("CLIPBOARD"), type = copied_picture] {
        std::string out;
        clipboard->read(type.c_str(), out, patience);
        return out;
    });
}

// what's dragged

static constexpr const char* saves = "XdndDirectSave0"; // a file that isn't there yet, like a picture on a website. the other program says what it's called, and saves it where it's told to (xds)

namespace {
    struct t_source { // the other program
        Window window = None;
        int version = 0;
        std::vector<std::string> types;
        std::string picture; // the type of one that has no name
        given::t_offer offer;
        bool asked = false;  // for the list of files
        bool taken = false;  // where it was last
    };
}
static t_source source;

static void tell(Display* display, Window window, const char* what, const long (&data)[5]) {
    XEvent event = {};
    event.type = ClientMessage;
    event.xclient.window = window;
    event.xclient.message_type = XInternAtom(display, what, False);
    event.xclient.format = 32;
    std::copy(data, data + 5, event.xclient.data.l);
    int (*const before)(Display*, XErrorEvent*) = XSetErrorHandler([](Display*, XErrorEvent*) { return 0; }); // it's gone when that program crashed
    XSendEvent(display, window, False, NoEventMask, &event);
    XSync(display, False);
    XSetErrorHandler(before);
}

template<class T> static std::vector<T> property_of(Display* display, Window window, const char* name) {
    Atom is = None;
    int format = 0;
    unsigned long count = 0, left = 0;
    unsigned char* data = nullptr;
    std::vector<T> out;
    int (*const before)(Display*, XErrorEvent*) = XSetErrorHandler([](Display*, XErrorEvent*) { return 0; });
    if (XGetWindowProperty(display, window, XInternAtom(display, name, False), 0, 4096, False, AnyPropertyType, &is, &format, &count, &left, &data) == Success && format == (sizeof(T) == 1 ? 8 : 32)) // 32 bits are a long
        out.assign((const T*)data, (const T*)data + count);
    if (data)
        XFree(data);
    XSetErrorHandler(before);
    return out;
}

static std::vector<std::string> types_of(Display* display, const XClientMessageEvent& enters) {
    std::vector<Atom> atoms = { (Atom)enters.data.l[2], (Atom)enters.data.l[3], (Atom)enters.data.l[4] };
    if (enters.data.l[1] & 1) // more than there's room for in the message
        atoms = property_of<Atom>(display, (Window)enters.data.l[0], "XdndTypeList");
    std::vector<std::string> out;
    for (const Atom atom : atoms)
        if (char* const name = atom != None ? XGetAtomName(display, atom) : nullptr) {
            out.push_back(name);
            XFree(name);
        }
    return out;
}

static void ask(Time time) { // for the list of files. it needs the time of a message for that
    source.asked = true;
    if (std::string list; has(source.types, lists[0]) && t_selection("XdndSelection", time).read(lists[0], list, moment))
        source.offer.paths = files_in(list);
}

static bool written(int watch) { // a file in the folder is complete, whoever writes it has closed it. false when nothing happens for too long
    alignas(inotify_event) char events[4096];
    for (bool complete = false;;) {
        pollfd one = { watch, POLLIN, 0 };
        if (poll(&one, 1, complete ? 50 : (int)(patience * 1000.f)) <= 0) // it may still get another name
            return complete;
        const ssize_t size = read(watch, events, sizeof(events));
        for (ssize_t at = 0; at < size; at += (ssize_t)sizeof(inotify_event) + ((const inotify_event*)(events + at))->len)
            complete |= (((const inotify_event*)(events + at))->mask & (IN_CLOSE_WRITE | IN_MOVED_TO)) != 0;
    }
}

static bool settled(const std::string& folder) { // like written(), but it only looks. the system has just so many of what tells it, and other programs may have taken them all
    uintmax_t size = 0;
    for (int same = 0, left = (int)(patience * 20.f); left > 0; left--) {
        std::error_code error;
        uintmax_t now = 0;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error))
            now += entry.file_size(error);
        same = now == size ? same + 1 : 0;
        if (now != size)
            left = (int)(patience * 20.f);
        else if (now > 0 && same == 6)
            return true;
        size = now;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return false;
}

static std::string save(t_selection& dragged, Window from, const std::string& name, const std::function<void()>& finish) {
    std::error_code error;
    std::string folder = (std::filesystem::temp_directory_path(error) / "celosui-XXXXXX").string(), answer, out;
    if (error || !mkdtemp(folder.data())) {
        finish();
        return out;
    }
    const int watch = inotify_init1(IN_CLOEXEC);
    inotify_add_watch(watch, folder.c_str(), IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE | IN_MOVED_TO);
    dragged.write(from, saves, "text/plain", platform::address_of(folder + '/' + given::only_name(name)));
    dragged.read(saves, answer, patience);
    if (answer.starts_with('F')) // it can't, but it has what would be in it
        dragged.read("application/octet-stream", out, patience);
    finish();
    if (answer.starts_with('S') && (watch != -1 ? written(watch) : settled(folder))) // some only begin now
        for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
            std::ifstream file(entry.path(), std::ios::binary);
            out.assign(std::istreambuf_iterator<char>(file), {});
        }
    if (watch != -1)
        close(watch);
    std::filesystem::remove_all(folder, error);
    return out;
}

static std::shared_ptr<given::t_contents> contents(Time time, Window window, long copy) { // of what isn't on the computer. then the other program is told that it was taken
    return later([dragged = std::make_shared<t_selection>("XdndSelection", time), window, copy, from = source.window, name = source.offer.names.front(), picture = source.picture] {
        const auto finish = [&] { dragged->tell(from, "XdndFinished", { (long)window, 1, copy, 0, 0 }); };
        if (picture.empty())
            return save(*dragged, from, name, finish);
        std::string out;
        dragged->read(picture.c_str(), out, patience);
        finish();
        return out;
    });
}

static bool hear(GLFWwindow* window, const void* x_event) { // true when it was about something that's dragged
    const XEvent& event = *(const XEvent*)x_event;
    if (event.type != ClientMessage)
        return false;
    Display* const display = event.xany.display;
    const XClientMessageEvent& message = event.xclient;
    const auto is = [&](const char* name) { return message.message_type == XInternAtom(display, name, False); };
    const ui::meanwhile in((ui::t_state*)glfwGetWindowUserPointer(window));
    if (is("XdndEnter")) {
        source = { .window = (Window)message.data.l[0], .version = (int)(message.data.l[1] >> 24 & 0xFF), .types = types_of(display, message) };
        const std::vector<char> name = has(source.types, saves) ? property_of<char>(display, source.window, saves) : std::vector<char>();
        if (source.picture = name.empty() ? picture_in(source.types) : ""; !source.picture.empty())
            source.offer.names.push_back(name_of(source.picture));
        else if (!name.empty())
            source.offer.names.emplace_back(name.begin(), std::find(name.begin(), name.end(), '\0'));
        return true;
    }
    const bool moves = is("XdndPosition"), drops = is("XdndDrop"), leaves = is("XdndLeave");
    if (!moves && !drops && !leaves)
        return false;
    if (source.window == None || (Window)message.data.l[0] != source.window)
        return true;
    const long copy = (long)XInternAtom(display, "XdndActionCopy", False);
    if (moves) {
        int x = 0, y = 0;
        Window child;
        XTranslateCoordinates(display, DefaultRootWindow(display), event.xany.window, (int)(message.data.l[2] >> 16 & 0xFFFF), (int)(message.data.l[2] & 0xFFFF), &x, &y, &child);
        if (!source.asked)
            ask((Time)message.data.l[3]);
        source.taken = given::drag(t_vec2((float)x, (float)y), source.offer);
        tell(display, source.window, "XdndStatus", { (long)event.xany.window, source.taken ? 3 : 2, 0, 0, source.taken ? copy : None }); // 2: wherever it goes on to
        return true;
    }
    if (drops && source.taken && source.offer.paths.empty())
        given::drop(contents((Time)message.data.l[2], event.xany.window, copy));
    else if (drops) {
        const bool taken = given::drop();
        tell(display, source.window, "XdndFinished", { (long)event.xany.window, taken, taken ? copy : None, 0, 0 });
    }
    else
        given::drag_ends();
    source = {};
    return true;
}

void celosia::given::take_drops() {
    GLFWwindow* const window = celosia_glfw::current_window();
    if (!window)
        return;
    if (glfwGetPlatform() != GLFW_PLATFORM_X11 || !celosia_glfw::x11::listen()) {
        take_from_glfw(window);
        return;
    }
    celosia_glfw::x11::drag_event = hear;
    Display* const display = glfwGetX11Display();
    const Atom version = 5;
    XChangeProperty(display, glfwGetX11Window(window), XInternAtom(display, "XdndAware", False), XA_ATOM, 32, PropModeReplace, (const unsigned char*)&version, 1);
}
#endif
