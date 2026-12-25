#ifndef _WIN32
#include "ibus.h"
#include "dbus.h"
#include <X11/Xutil.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <vector>

using namespace celosia;
using namespace celosia_glfw::dbus;
using clock_type = std::chrono::steady_clock;

extern "C" __attribute__((weak)) void celosui_x11_process(XEvent* event); // glfw's, see external/glfw_patch

namespace {
    struct t_context { // what a window is to them
        std::string path;        // its name there, empty while there's none
        uint32_t asked = 0;      // for one
        bool typing = false, knows = false; // text is typed in the window, and they were told
        ImRect at, told;         // where
        std::string composed;    // what's being put together
        int cursor = 0, marked_from = 0, marked_to = 0; // in letters
        bool shows = false;
        std::string left;        // what was when the text box took it over
        uint32_t next = 0;       // the first key after that
        XKeyEvent last{};        // that they were asked about
    };
    struct t_key {
        XEvent event;
        GLFWwindow* window;
        clock_type::time_point since;
        uint32_t serial = 0;     // 0 until they're asked
        bool again = false;      // for the second time
        bool answered = false, used = false;
    };
}
static t_context context;
static const ui::t_kept kept(ui::of_window, context);

// for all windows
static std::deque<t_key> pending; // the keys that they're asked about, in the order they came
static bool late = false;      // they didn't answer. until they do keys don't wait
static bool connected = false;
static int lost = 0;           // how many connections were
static clock_type::time_point tried;
static std::mutex guard;       // of what's below
static std::condition_variable came;
static std::vector<t_message> arrived;
static bool listens = false;
static t_connection bus;       // last, so it's closed before the rest is gone

static ui::t_state* state_of(GLFWwindow* window) { return (ui::t_state*)glfwGetWindowUserPointer(window); }

static std::string line_of(const std::string& path, std::string_view begins) { // what comes after that in the first line that does
    std::ifstream file(path);
    for (std::string line; std::getline(file, line); )
        if (line.starts_with(begins))
            return line.substr(begins.size());
    return "";
}

static std::string address() { // there's a file with it for each display, empty while they aren't there
    const auto given = [](const char* name) { const char* const value = getenv(name); return std::string(value ? value : ""); };
    if (const std::string direct = given("IBUS_ADDRESS"); !direct.empty())
        return direct;
    if (const std::string file = given("IBUS_ADDRESS_FILE"); !file.empty())
        return line_of(file, "IBUS_ADDRESS=");
    std::string machine = line_of("/var/lib/dbus/machine-id", ""), folder = given("XDG_CONFIG_HOME");
    if (machine.empty())
        machine = line_of("/etc/machine-id", "");
    if (folder.empty())
        folder = given("HOME") + "/.config";
    const std::string display = given("DISPLAY"); // computer:number.screen
    const size_t colon = std::min(display.find(':'), display.size());
    const std::string computer = colon == 0 ? "unix" : display.substr(0, colon), number = display.substr(std::min(colon + 1, display.size()));
    std::string all;
    for (const std::string& name : { "unix-" + given("WAYLAND_DISPLAY"), computer + "-" + number.substr(0, number.find('.')) })
        if (const std::string found = line_of(folder + "/ibus/bus/" + machine + "-" + name, "IBUS_ADDRESS="); !found.empty())
            all += (all.empty() ? "" : ";") + found;
    return all;
}

bool celosia_glfw::ibus::runs() {
    const char* const chosen = getenv("XMODIFIERS");
    return &celosui_x11_process && chosen && (strstr(chosen, "@im=ibus") || strstr(chosen, "@im=fcitx")) && dbus::runs(address());
}

static bool connect() {
    const clock_type::time_point now = clock_type::now();
    if (connected || now - tried < std::chrono::seconds(1))
        return connected;
    tried = now;
    static std::string last;
    if (std::string found = address(); !found.empty()) // when fcitx starts again it's empty for a while longer
        last = std::move(found);
    connected = bus.open(last, [](t_message& message) { // on its thread
        bool wakes;
        {
            const std::lock_guard lock(guard);
            wakes = arrived.empty() && !listens;
            arrived.push_back(std::move(message));
        }
        came.notify_one();
        if (wakes)
            platform::wake();
    });
    return connected;
}

static const char* const service = "org.freedesktop.IBus", * const of_context = "org.freedesktop.IBus.InputContext";

static uint32_t call(const std::string& path, const char* interface, const char* member, const char* signature, const t_writer& values, bool wants_answer) {
    t_message message;
    message.wants_answer = wants_answer;
    message.starts = false; // fcitx's session has ibus installed as well, maybe
    message.destination = service;
    message.path = path;
    message.interface = interface;
    message.member = member;
    message.signature = signature;
    message.body = values.bytes;
    return bus.send(std::move(message));
}

static void say(const char* member, const char* signature = "", const t_writer& values = {}) { // about the window
    call(context.path, of_context, member, signature, values, false);
}

static void greet() { // the window gets a context, once
    if (!context.path.empty() || context.asked || !connect())
        return;
    t_writer name;
    name.text(program_invocation_short_name);
    context.asked = call("/org/freedesktop/IBus", service, "CreateInputContext", "s", name, true);
}

static bool same(const ImRect& a, const ImRect& b) { return a.Min.x == b.Min.x && a.Min.y == b.Min.y && a.Max.x == b.Max.x && a.Max.y == b.Max.y; }

static void tell() { // whether text is typed and where, their list to pick from opens there
    if (context.path.empty())
        return;
    if (context.typing) {
        const ImVec2 window = platform::window_rect().Min;
        const ImRect at(context.at.Min + window, context.at.Max + window);
        if (!same(at, context.told)) {
            t_writer values;
            for (const float value : { at.Min.x, at.Min.y, at.Max.x - at.Min.x, at.Max.y - at.Min.y })
                values.number((int32_t)value);
            say("SetCursorLocation", "iiii", values);
            context.told = at;
        }
    }
    if (context.knows != context.typing) {
        context.knows = context.typing;
        say(context.knows ? "FocusIn" : "FocusOut");
    }
}

static void ask(t_key& key) {
    KeySym symbol = NoSymbol;
    XLookupString(&key.event.xkey, nullptr, 0, &symbol, nullptr);
    t_writer values;
    values.number((uint32_t)symbol);
    values.number((uint32_t)key.event.xkey.keycode - 8);
    values.number((uint32_t)key.event.xkey.state | (key.event.type == KeyRelease ? 1u << 30 : 0));
    key.serial = call(context.path, of_context, "ProcessKeyEvent", "uuu", values, true);
    context.last = key.event.xkey;
    if (!context.left.empty() && !context.next)
        context.next = key.serial;
}

bool celosia_glfw::ibus::ask(GLFWwindow* window, const XEvent& event) {
    if (gives)
        return false;
    const ui::meanwhile in(state_of(window));
    if (context.typing)
        greet();
    if (!context.typing || !connected || (late && context.path.empty()))
        return false;
    pending.push_back({ event, window, clock_type::now() });
    if (!context.path.empty()) {
        tell();
        ::ask(pending.back());
    }
    return true;
}

static void type(std::string_view letters) {
    if (!context.left.empty() && letters == context.left) { // some type what was given up all the same
        context.left.clear();
        return;
    }
    unsigned int c;
    for (size_t at = 0; at < letters.size(); ) {
        at += (size_t)ImMax(1, ImTextCharFromUtf8(&c, letters.data() + at, letters.data() + letters.size()));
        input::add_char(c);
    }
    windows::happened();
}

static void give(XEvent event) {
    celosia_glfw::ibus::gives = true;
    celosui_x11_process(&event);
    celosia_glfw::ibus::gives = false;
}

static void give_back() { // in the order they came
    while (!pending.empty() && pending.front().answered) {
        const t_key key = pending.front();
        pending.pop_front();
        if (!key.used || key.event.type == KeyRelease) // glfw doesn't mind when something goes up that never went down
            give(key.event);
    }
}

static int bytes_of(const std::string& text, int letters) { // the first ones in there
    int at = 0;
    for (; letters > 0 && at < (int)text.size(); letters--)
        for (at++; at < (int)text.size() && (text[at] & 0xC0) == 0x80; at++);
    return at;
}

static void show() {
    if (context.shows)
        input::add_composition(context.composed, bytes_of(context.composed, context.cursor), bytes_of(context.composed, context.marked_from), bytes_of(context.composed, context.marked_to));
    else
        input::add_composition("", 0);
    windows::happened();
}

static bool begins(t_reader& in, std::string_view signature) { // one of ibus' own in a value of any type, they all have a name and room for more in front
    if (in.signature() != signature)
        in.broken = true;
    in.align(8);
    in.text();
    std::string_view more = "a{sv}";
    in.skip(more);
    return !in.broken;
}

static std::string_view text_in(t_reader& in, int* marked_from = nullptr, int* marked_to = nullptr) { // the letters, and how they look
    if (!begins(in, "(sa{sv}sv)"))
        return {};
    const std::string_view letters = in.text();
    if (begins(in, "(sa{sv}av)"))
        for (const size_t end = in.array(1); in.at < end && begins(in, "(sa{sv}uuuu)"); ) {
            const uint32_t kind = in.number<uint32_t>(), look = in.number<uint32_t>(), from = in.number<uint32_t>(), to = in.number<uint32_t>();
            (void)look;
            if (kind == 3 && marked_from) { // a background of its own
                *marked_from = (int)ImMin(from, 1u << 20);
                *marked_to = (int)ImMin(to, 1u << 20);
            }
        }
    return letters;
}

static void press(uint32_t symbol, uint32_t code, uint32_t state) { // a key of theirs, or one they were asked about: some pass it on that way
    if (!context.last.display)
        return;
    XEvent event{};
    event.xkey = context.last;
    event.type = state & 1u << 30 ? KeyRelease : KeyPress;
    event.xkey.keycode = code ? code + 8 : XKeysymToKeycode(event.xkey.display, symbol);
    event.xkey.state = state & 0x7FFF; // the keys held and the layout
    event.xkey.time = context.last.time++; // glfw drops a second one of the same time
    give(event);
}

static void hear(const t_message& message) { // about the window
    t_reader in = { .bytes = message.body };
    if (message.member == "CommitText")
        type(text_in(in));
    else if (message.member == "UpdatePreeditText") {
        context.marked_from = context.marked_to = 0;
        context.composed = text_in(in, &context.marked_from, &context.marked_to);
        context.cursor = (int)in.number<uint32_t>();
        context.shows = in.number<uint32_t>() != 0;
        show();
    }
    else if (message.member == "ShowPreeditText" || message.member == "HidePreeditText") {
        context.shows = message.member == "ShowPreeditText";
        show();
    }
    else if (message.member == "ForwardKeyEvent") {
        const uint32_t symbol = in.number<uint32_t>(), code = in.number<uint32_t>(), state = in.number<uint32_t>();
        press(symbol, code, state);
    }
}

static void lose(bool again) { // they were stopped or don't answer. again: or were started again, the keys are for the new ones then
    bus.close();
    connected = false;
    lost++;
    {
        const std::lock_guard lock(guard);
        arrived.clear();
    }
    windows::each([] {
        t_context empty;
        empty.typing = context.typing;
        empty.at = context.at;
        std::swap(context, empty);
        if (empty.shows) { // it stays, as it is
            type(empty.composed);
            show();
        }
    });
    if (again)
        tried = {};
    for (t_key& key : pending) {
        const ui::meanwhile now(state_of(key.window));
        if (again && !key.answered)
            greet();
        key.serial = 0;
        key.again = true;
        key.answered |= !connected;
    }
    give_back();
}

static void begin(std::string_view path) { // the window's context is there
    context.asked = 0;
    context.path = path;
    t_writer abilities;
    abilities.number(1u | 8u); // it shows what's being put together, and says when the window has the focus
    say("SetCapabilities", "u", abilities);
    tell();
}

static void take(const t_message& message) {
    if (message.type == t_message::signal && message.interface == of_context)
        windows::each([&] {
            if (!context.path.empty() && context.path == message.path)
                hear(message);
        });
    else if (message.type == t_message::gone)
        lose(false);
    else if (message.answers) {
        const auto key = std::find_if(pending.begin(), pending.end(), [&](const t_key& key) { return key.serial == message.answers; });
        if (message.type == t_message::error) { // fcitx' bus is still there when it isn't
            lose(key != pending.end() && !key->again);
            return;
        }
        late = false;
        t_reader in = { .bytes = message.body };
        if (key != pending.end()) {
            key->answered = true;
            key->used = in.number<uint32_t>() != 0;
            {
                const ui::meanwhile now(state_of(key->window));
                if (context.next == key->serial) {
                    context.left.clear();
                    context.next = 0;
                }
            }
            give_back();
            return;
        }
        windows::each([&] {
            if (context.asked == message.answers)
                begin(in.text());
        });
        for (t_key& key : pending)
            if (!key.serial) {
                const ui::meanwhile now(state_of(key.window));
                if (!context.path.empty())
                    ::ask(key);
            }
    }
}

bool celosia_glfw::ibus::waits() { return !pending.empty(); }

bool celosia_glfw::ibus::leads(XKeyEvent key) {
    const KeySym symbol = XLookupKeysym(&key, 0);
    return symbol == XK_Tab || symbol == XK_Return || symbol == XK_KP_Enter || symbol == XK_Escape;
}

bool celosia_glfw::ibus::may_lead() {
    return std::any_of(pending.begin(), pending.end(), [](const t_key& key) { return key.event.type == KeyPress && leads(key.event.xkey); });
}

void celosia_glfw::ibus::listen(int milliseconds) {
    if (!connected)
        return;
    const clock_type::time_point until = clock_type::now() + std::chrono::milliseconds(milliseconds);
    for (std::vector<t_message> now;; now.clear()) {
        {
            std::unique_lock lock(guard);
            listens = true;
            if (!pending.empty())
                came.wait_until(lock, until, [] { return !arrived.empty(); });
            listens = false;
            now.swap(arrived);
        }
        if (now.empty())
            break;
        const int before = lost;
        for (size_t i = 0; i < now.size() && lost == before; i++)
            take(now[i]);
    }
    if (!pending.empty() && clock_type::now() - pending.front().since > std::chrono::seconds(3)) {
        late = true;
        lose(false);
    }
}

void celosia_glfw::ibus::set_text_input(const ImRect* cursor) {
    context.typing = cursor != nullptr;
    const bool moved = cursor && !same(*cursor, context.at);
    if (cursor) {
        context.at = *cursor;
        greet();
    }
    if (context.knows != context.typing || (moved && context.shows)) // otherwise with the next key
        tell();
}

void celosia_glfw::ibus::end_composition() {
    if (context.path.empty())
        return;
    context.left = context.shows ? context.composed : "";
    context.next = 0;
    context.composed.clear();
    context.shows = false;
    say("Reset");
}

void celosia_glfw::ibus::forget(GLFWwindow* window) {
    std::erase_if(pending, [&](const t_key& key) { return key.window == window; });
}

void celosia_glfw::ibus::close_window(GLFWwindow* window) {
    forget(window);
    if (!context.path.empty())
        call(context.path, "org.freedesktop.IBus.Service", "Destroy", "", {}, false);
    context = {};
}

void celosia_glfw::ibus::close() {
    bus.close();
    connected = false;
    pending.clear();
    arrived.clear();
    tried = {};
}
#endif
