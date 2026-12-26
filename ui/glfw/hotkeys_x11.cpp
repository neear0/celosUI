#ifndef _WIN32 // see hotkeys_win32.cpp
#include "ui_glfw.h"
#include "hotkeys.h"
#include "listener_x11.h"
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <algorithm>
#include <mutex>

// keys that work while another program is in front. on x11 the first one to ask for them has them, on a connection of its own here

using namespace celosia;

namespace {
    struct t_keys {
        t_id id = 0;
        int code = 0; // the key's number for x11, 0 when there's none
        bool control = false, shift = false, alt = false, super = false;
    };
    class t_grabs { // all of it is for the listener's thread
    public:
        explicit t_grabs(Display* display);
        int hears(XEvent* event);
    private:
        struct t_grab {
            t_keys keys;
            unsigned int held = 0;
            bool down = false;
        };
        unsigned int held(const t_keys& keys) const { return (keys.control ? ControlMask : 0) | (keys.shift ? ShiftMask : 0) | (keys.alt ? alt : 0) | (keys.super ? super : 0); }
        bool take(const t_grab& grab);
        void let_go(const t_grab& grab);
        template<class F> void each_lock(const F& f) const { // the keys work whatever is locked, but x11 wants to be asked for each of these
            for (int i = 0; i < 8; i++) {
                const unsigned int on = (i & 1 ? LockMask : 0) | (i & 2 ? number : 0) | (i & 4 ? scroll : 0);
                if ((!(i & 2) || number) && (!(i & 4) || scroll))
                    f(on);
            }
        }
        Display* const display;
        const Window root;
        unsigned int alt = 0, super = 0, number = 0, scroll = 0; // which of x11's modifiers they are
        int keyboard = 0; // the type of the keyboard's own events
        std::vector<t_grab> grabs;
        int version = 0;
    };
}
static std::mutex& guard = *new std::mutex; // of the next three
static std::vector<t_keys>& wanted = *new std::vector<t_keys>;
static bool everywhere = true; // they do whatever window is in front
static int version = 0;
static auto& listener = *new std::unique_ptr<celosia_glfw::x11::t_listener>;
static std::vector<platform::t_asked_keys> last; // what they were made from
static bool quiet = false; // the user picks some

void celosia_glfw::hotkeys::again() {
    if (!last.empty())
        platform::take_keys(std::vector<platform::t_asked_keys>(last), quiet);
}

static void read_again() { // the layout itself is another one, or the keyboard is
    XMappingEvent all = {};
    all.type = MappingNotify;
    all.display = glfwGetX11Display();
    all.request = MappingKeyboard;
    int least = 0, most = 0;
    XDisplayKeycodes(all.display, &least, &most);
    all.first_keycode = least;
    all.count = most - least + 1;
    XRefreshKeyboardMapping(&all); // glfw doesn't
    celosia_glfw::hotkeys::again();
}

t_grabs::t_grabs(Display* display) : display(display), root(DefaultRootWindow(display)) {
    XkbSetDetectableAutoRepeat(display, True, nullptr);
    int code, errors, major = XkbMajorVersion, minor = XkbMinorVersion;
    if (XkbQueryExtension(display, &code, &keyboard, &errors, &major, &minor))
        XkbSelectEventDetails(display, XkbUseCoreKbd, XkbStateNotify, XkbGroupStateMask, XkbGroupStateMask);
}

bool t_grabs::take(const t_grab& grab) {
    if (grab.keys.code <= 0 || (grab.keys.alt && !alt) || (grab.keys.super && !super))
        return false;
    const int before = celosia_glfw::x11::forgiven(display);
    each_lock([&](unsigned int on) { XGrabKey(display, grab.keys.code, grab.held | on, root, False, GrabModeAsync, GrabModeAsync); });
    if (celosia_glfw::x11::forgiven(display) == before)
        return true;
    let_go(grab); // another program has some of them
    return false;
}

void t_grabs::let_go(const t_grab& grab) {
    each_lock([&](unsigned int on) { XUngrabKey(display, grab.keys.code, grab.held | on, root); });
}

int t_grabs::hears(XEvent* event) {
    if (event && (event->type == KeyPress || event->type == KeyRelease)) {
        for (t_grab& grab : grabs) {
            if (grab.keys.code != (int)event->xkey.keycode)
                continue;
            const bool now = event->type == KeyPress && (event->xkey.state & (ControlMask | ShiftMask | alt | super)) == grab.held;
            if (now && !grab.down) // it comes again while it's held
                ui::call([id = grab.keys.id, time = event->xkey.time] {
                    celosia_glfw::x11::user_asked("_TIME" + std::to_string(time));
                    platform::hotkey_pressed(id);
                });
            grab.down = now;
        }
        return 0;
    }
    if (event) {
        if (event->type == MappingNotify && event->xmapping.request != MappingPointer)
            ui::call(read_again);
        else if (keyboard && event->type == keyboard && reinterpret_cast<XkbEvent*>(event)->any.xkb_type == XkbStateNotify)
            ui::call(celosia_glfw::hotkeys::again); // the user went to another layout, a letter may be on another key there
        return 0;
    }
    std::vector<t_keys> all;
    bool everywhere;
    {
        const std::lock_guard lock(guard);
        if (version == ::version)
            return -1;
        version = ::version;
        all = wanted;
        everywhere = ::everywhere;
    }
    for (const t_grab& grab : grabs)
        let_go(grab);
    grabs.clear();
    alt = XkbKeysymToModifiers(display, XK_Alt_L);
    super = XkbKeysymToModifiers(display, XK_Super_L);
    number = XkbKeysymToModifiers(display, XK_Num_Lock);
    scroll = XkbKeysymToModifiers(display, XK_Scroll_Lock);
    for (const t_keys& keys : all) {
        const t_grab grab = { keys, held(keys) };
        const bool taken = take(grab);
        if (taken)
            grabs.push_back(grab);
        ui::call([id = keys.id, works = taken && everywhere] { platform::hotkey_works(id, works); });
    }
    return -1;
}

static void end() {
    listener.reset();
    last.clear();
}

void celosia::platform::take_keys(const std::vector<t_asked_keys>& all, bool picking) {
    last = all;
    quiet = picking;
    const bool elsewhere = celosia_glfw::hotkeys::by_portal(all) || picking, wayland = celosia_glfw::hotkeys::in_wayland();
    std::vector<t_keys> now;
    for (const t_asked_keys& one : elsewhere ? std::vector<t_asked_keys>() : all) {
        bool shift = false;
        const int key = one.keys.key ? one.keys.key : key_with(one.keys.sign, &shift), glfw = key ? celosia_glfw::key_of(key) : -1;
        now.push_back({ one.id, glfw != -1 ? glfwGetKeyScancode(glfw) : 0, one.keys.control, one.keys.shift || shift, one.keys.alt, one.keys.super });
    }
    {
        const std::lock_guard lock(guard);
        wanted = std::move(now);
        everywhere = !wayland;
        version++;
    }
    if (listener)
        return listener->poke();
    if (all.empty() || elsewhere)
        return;
    at_end(end);
    listener = std::make_unique<celosia_glfw::x11::t_listener>([grabs = std::shared_ptr<t_grabs>()](Display* display, XEvent* event) mutable {
        if (!grabs)
            grabs = std::make_shared<t_grabs>(display);
        return grabs->hears(event);
    });
}
#endif
