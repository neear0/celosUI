#pragma once
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <poll.h>
#include <string>
#include <thread>
#include <vector>

// a connection of its own, as another program would have. its errors don't matter, whoever it talks to may be gone
class t_own_display {
public:
    Display* const display;
    Atom atom(const char* name) const { return XInternAtom(display, name, False); }

    t_own_display() : display(XOpenDisplay(nullptr)) {
        static const bool listens = (before = XSetErrorHandler(on_error), true);
        (void)listens;
        const std::lock_guard lock(guard);
        all.push_back(display);
    }
    ~t_own_display() {
        XCloseDisplay(display);
        const std::lock_guard lock(guard);
        std::erase(all, display);
    }
    t_own_display(const t_own_display&) = delete;

private:
    static inline std::mutex guard; // of the next one
    static inline std::vector<Display*> all;
    static inline int (*before)(Display*, XErrorEvent*) = nullptr;
    static int on_error(Display* display, XErrorEvent* error) {
        {
            const std::lock_guard lock(guard);
            if (std::find(all.begin(), all.end(), display) != all.end())
                return 0;
        }
        return before(display, error);
    }
};

// another program for the window test: what it has can be dragged to a window, is in the clipboard or selected. it answers by itself, on
// a thread of its own. what's large it gives in parts, and a file that isn't there yet it saves where it's told to
class t_giver : t_own_display {
public:
    struct t_thing { std::string type, bytes; };
    enum e_file { none, saves_at_once, saves_later, cannot }; // none: all it has is in things. cannot: it says so, what's in it is application/octet-stream

    std::atomic<bool> hangs = false;            // it doesn't answer anymore
    std::atomic<int> answers = 0;               // of the window, how often it did
    std::atomic<bool> taken = false;            // the last one of them
    std::atomic<bool> finished = false;

    t_giver() {
        window = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 1, 1, 0, 0, 0);
        XSync(display, False);
        thread = std::thread([this] { listen(); });
    }
    ~t_giver() {
        stops = true;
        thread.join();
    }
    void has(const std::vector<t_thing>& what, e_file file = none, const char* name = "") {
        const std::lock_guard lock(mutex);
        things = what;
        saves = file;
        if (saves != none) {
            things.push_back({ "XdndDirectSave0", "" });
            XChangeProperty(display, window, atom("XdndDirectSave0"), atom("text/plain"), 8, PropModeReplace, (const unsigned char*)name, (int)strlen(name));
        }
        finished = taken = false;
        answers = 0;
    }
    void copy() { own("CLIPBOARD"); }
    void select() { own("PRIMARY"); }
    void ask(const char* selection) { // for the text somebody else has there. it's in told once that heard
        const std::lock_guard lock(mutex);
        heard = false;
        XConvertSelection(display, atom(selection), atom("UTF8_STRING"), atom("GIVER_ASKED"), window, CurrentTime);
        XSync(display, False);
    }
    std::string told;
    std::atomic<bool> heard = false;
    void drag(Window to, int x, int y) { // on the screen. the window answers whether it takes it there
        const std::lock_guard lock(mutex);
        if (target != to) {
            own("XdndSelection");
            std::vector<Atom> types;
            for (const t_thing& thing : things)
                types.push_back(atom(thing.type.c_str()));
            XChangeProperty(display, window, atom("XdndTypeList"), XA_ATOM, 32, PropModeReplace, (const unsigned char*)types.data(), (int)types.size());
            types.resize(larger((int)types.size(), 3), None);
            tell(to, "XdndEnter", { (long)window, 5 << 24 | (things.size() > 3), (long)types[0], (long)types[1], (long)types[2] });
        }
        target = to;
        tell(to, "XdndPosition", { (long)window, 0, x << 16 | y, CurrentTime, (long)atom("XdndActionCopy") });
    }
    void leave() { end("XdndLeave"); }
    void drop() { end("XdndDrop"); }
    void crash() { // its window is gone from now on
        const std::lock_guard lock(mutex);
        hangs = true;
        XDestroyWindow(display, window);
        XSync(display, False);
    }

private:
    struct t_parts { Window to; Atom property, type; std::string bytes; size_t at; };
    static int larger(int a, int b) { return a > b ? a : b; }
    void own(const char* selection) {
        XSetSelectionOwner(display, atom(selection), window, CurrentTime);
        XSync(display, False);
    }
    void tell(Window to, const char* what, const long (&data)[5]) {
        XEvent event = {};
        event.type = ClientMessage;
        event.xclient.window = to;
        event.xclient.message_type = atom(what);
        event.xclient.format = 32;
        std::copy(data, data + 5, event.xclient.data.l);
        XSendEvent(display, to, False, NoEventMask, &event);
        XSync(display, False);
    }
    void end(const char* how) {
        const std::lock_guard lock(mutex);
        tell(target, how, { (long)window, 0, CurrentTime, 0, 0 });
        target = None;
    }
    static void write_file(const std::string& path, const std::string& bytes, bool slowly) {
        const std::string another = std::filesystem::path(path).parent_path() / ".being written";
        std::ofstream file(slowly ? another : path, std::ios::binary);
        for (size_t i = 0; i < bytes.size(); i += 4) {
            file << bytes.substr(i, 4) << std::flush;
            if (slowly)
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        file.close();
        if (slowly)
            std::filesystem::rename(another, path);
    }
    std::string save() { // where it's told to
        Atom is = None;
        int format = 0;
        unsigned long count = 0, left = 0;
        unsigned char* data = nullptr;
        XGetWindowProperty(display, window, atom("XdndDirectSave0"), 0, 4096, False, AnyPropertyType, &is, &format, &count, &left, &data);
        std::string where = data ? (const char*)data : "";
        if (data)
            XFree(data);
        if (!where.starts_with("file:///"))
            return "E";
        saved_to = where.substr(7);
        if (saves == saves_at_once)
            write_file(saved_to, "at once", false);
        return saves == cannot ? "F" : "S";
    }
    void give(const XSelectionRequestEvent& asks) {
        XEvent answer = {};
        answer.type = SelectionNotify;
        answer.xselection = { SelectionNotify, 0, True, display, asks.requestor, asks.selection, asks.target, asks.property, asks.time };
        if (asks.target == atom("TARGETS")) {
            std::vector<Atom> types;
            for (const t_thing& thing : things)
                types.push_back(atom(thing.type.c_str()));
            XChangeProperty(display, asks.requestor, asks.property, XA_ATOM, 32, PropModeReplace, (const unsigned char*)types.data(), (int)types.size());
        }
        else {
            const auto thing = std::find_if(things.begin(), things.end(), [&](const t_thing& one) { return atom(one.type.c_str()) == asks.target; });
            if (thing == things.end())
                answer.xselection.property = None;
            else {
                const std::string bytes = thing->type == "XdndDirectSave0" ? save() : thing->bytes;
                if (bytes.size() > part) {
                    const long size = (long)bytes.size();
                    XSelectInput(display, asks.requestor, PropertyChangeMask);
                    XChangeProperty(display, asks.requestor, asks.property, atom("INCR"), 32, PropModeReplace, (const unsigned char*)&size, 1);
                    parts.push_back({ asks.requestor, asks.property, asks.target, bytes, 0 });
                }
                else
                    XChangeProperty(display, asks.requestor, asks.property, asks.target, 8, PropModeReplace, (const unsigned char*)bytes.data(), (int)bytes.size());
            }
        }
        XSendEvent(display, asks.requestor, False, NoEventMask, &answer);
        XSync(display, False);
    }
    void hear(const XSelectionEvent& event) {
        Atom is = None;
        int format = 0;
        unsigned long count = 0, left = 0;
        unsigned char* data = nullptr;
        if (event.property != None)
            XGetWindowProperty(display, window, event.property, 0, 65536, True, AnyPropertyType, &is, &format, &count, &left, &data);
        told = data ? std::string((const char*)data, count) : "";
        if (data)
            XFree(data);
        heard = true;
    }
    void go_on(const XPropertyEvent& event) { // the last part was read
        for (size_t i = 0; i < parts.size(); i++) {
            t_parts& one = parts[i];
            if (one.to != event.window || one.property != event.atom || event.state != PropertyDelete)
                continue;
            const std::string bytes = one.bytes.substr(one.at, part);
            XChangeProperty(display, one.to, one.property, one.type, 8, PropModeReplace, (const unsigned char*)bytes.data(), (int)bytes.size());
            XSync(display, False);
            one.at += bytes.size();
            if (bytes.empty())
                parts.erase(parts.begin() + (ptrdiff_t)i);
            return;
        }
    }
    void listen() {
        while (!stops) {
            pollfd connection = { ConnectionNumber(display), POLLIN, 0 };
            poll(&connection, 1, 10);
            const std::lock_guard lock(mutex);
            while (!hangs && XPending(display)) {
                XEvent event;
                XNextEvent(display, &event);
                if (event.type == SelectionRequest)
                    give(event.xselectionrequest);
                else if (event.type == SelectionNotify)
                    hear(event.xselection);
                else if (event.type == PropertyNotify)
                    go_on(event.xproperty);
                else if (event.type == ClientMessage && event.xclient.message_type == atom("XdndStatus")) {
                    taken = event.xclient.data.l[1] & 1;
                    answers++;
                }
                else if (event.type == ClientMessage && event.xclient.message_type == atom("XdndFinished")) {
                    taken = event.xclient.data.l[1] & 1;
                    finished = true;
                    if (saves == saves_later)
                        std::thread(write_file, saved_to, "a while later", true).detach();
                }
            }
        }
    }

    static constexpr size_t part = 200000;
    Window window = None, target = None;
    std::vector<t_thing> things;
    std::vector<t_parts> parts;
    e_file saves = none;
    std::string saved_to;
    std::recursive_mutex mutex;
    std::thread thread;
    std::atomic<bool> stops = false;
};
