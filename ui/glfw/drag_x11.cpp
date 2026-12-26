#include "../glfw/ui_glfw.h"
#include <algorithm>
#include <utility>

// the window manager moves the window along with the mouse, or pulls its edges (_NET_WM_MOVERESIZE), like it does for the other
// apps that draw their own titlebar. so it snaps the way everything else does there and goes past the edge of the screen, where
// gnome and kde stop a window that moves itself

#ifdef _WIN32
bool celosia_glfw::x11::drag(GLFWwindow*, int, t_vec2) { return false; }
void celosia_glfw::x11::took(GLFWwindow*) {}
void celosia_glfw::x11::mouse_moved() {}
void celosia_glfw::x11::mouse_button(GLFWwindow*, bool) {}
void celosia_glfw::x11::offer_to_wait(GLFWwindow*) {}
void celosia_glfw::x11::stop_waiting() {}
void celosia_glfw::x11::draws() {}
bool celosia_glfw::x11::drawn() { return false; }
void celosia_glfw::x11::answer() {}
bool celosia_glfw::x11::listen() { return false; }
void celosia_glfw::x11::refuse_drops(GLFWwindow*) {}
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>
#include <X11/extensions/sync.h>

// while an edge is pulled the window manager can wait for a frame of the new size before it shows either (_NET_WM_SYNC_REQUEST).
// it says so before it resizes the window, and the window sets a counter once the frame is on the screen. without that the
// window is shown with the frame of the old size in it, over and over

extern "C" __attribute__((weak)) int (*celosui_x11_event)(GLFWwindow* window, const XEvent* event); // sees them before glfw does, which doesn't get those it's true for. see external/glfw_patch. not there in an app that brings its own glfw

namespace {
    struct t_wait {
        XSyncCounter counter = None;
        XSyncValue asked{}; // what it should become
        enum e_state { none, for_the_size, for_a_frame, for_the_screen } state = none;
        std::chrono::steady_clock::time_point since;
    };
}
static t_wait waits;

static int look_at(GLFWwindow* window, const XEvent* event) { // no window: it's for all of them
    if (celosia_glfw::x11::wheel && celosia_glfw::x11::wheel(event))
        return 1;
    if (!window)
        return 0;
    if (celosia_glfw::x11::drag_event && celosia_glfw::x11::drag_event(window, event))
        return 1;
    const bool asks = event->type == ClientMessage && event->xclient.message_type == XInternAtom(event->xany.display, "WM_PROTOCOLS", False)
        && (Atom)event->xclient.data.l[0] == XInternAtom(event->xany.display, "_NET_WM_SYNC_REQUEST", False);
    if (!asks && event->type != ConfigureNotify)
        return 0;
    const celosia::ui::meanwhile in((celosia::ui::t_state*)glfwGetWindowUserPointer(window));
    if (asks) {
        XSyncIntsToValue(&waits.asked, (unsigned int)event->xclient.data.l[2], (int)event->xclient.data.l[3]);
        celosia_glfw::x11::waited_for += waits.state == t_wait::none;
        waits.state = t_wait::for_the_size; // it comes right after this
        waits.since = std::chrono::steady_clock::now();
    }
    else if (waits.state == t_wait::for_the_size) {
        waits.state = t_wait::for_a_frame;
        celosia::windows::happened(); // also when it's the one it had
    }
    return 0;
}

bool celosia_glfw::x11::listen() {
    if (&celosui_x11_event)
        celosui_x11_event = look_at;
    return &celosui_x11_event != nullptr;
}

void celosia_glfw::x11::refuse_drops(GLFWwindow* window) {
    if (glfwGetPlatform() == GLFW_PLATFORM_X11)
        XDeleteProperty(glfwGetX11Display(), glfwGetX11Window(window), XInternAtom(glfwGetX11Display(), "XdndAware", False));
}

void celosia_glfw::x11::offer_to_wait(GLFWwindow* window) {
    int unused;
    if (glfwGetPlatform() != GLFW_PLATFORM_X11 || !listen())
        return;
    Display* const display = glfwGetX11Display();
    if (!XSyncQueryExtension(display, &unused, &unused) || !XSyncInitialize(display, &unused, &unused))
        return;
    waits = {};
    waits.counter = XSyncCreateCounter(display, waits.asked);
    const long counter = (long)waits.counter;
    const Window handle = glfwGetX11Window(window);
    XChangeProperty(display, handle, XInternAtom(display, "_NET_WM_SYNC_REQUEST_COUNTER", False), XA_CARDINAL, 32, PropModeReplace, (const unsigned char*)&counter, 1);
    Atom* known = nullptr;
    int count = 0;
    XGetWMProtocols(display, handle, &known, &count);
    std::vector<Atom> protocols(known, known + count);
    if (known)
        XFree(known);
    protocols.push_back(XInternAtom(display, "_NET_WM_SYNC_REQUEST", False));
    XSetWMProtocols(display, handle, protocols.data(), (int)protocols.size());
}

void celosia_glfw::x11::stop_waiting() {
    if (waits.counter == None)
        return;
    XSyncDestroyCounter(glfwGetX11Display(), waits.counter);
    waited_for -= waits.state != t_wait::none;
    waits = {};
}

void celosia_glfw::x11::draws() {
    if (waits.state == t_wait::for_a_frame || waits.state == t_wait::for_the_size && std::chrono::steady_clock::now() - waits.since > std::chrono::milliseconds(50)) // none came
        waits.state = t_wait::for_the_screen;
}

bool celosia_glfw::x11::drawn() { return waits.state == t_wait::for_the_screen; }

void celosia_glfw::x11::answer() {
    waits.state = t_wait::none;
    waited_for--;
    XSyncSetCounter(glfwGetX11Display(), waits.counter, waits.asked);
    XFlush(glfwGetX11Display());
}

static std::vector<unsigned long> longs_of(Display* display, Window window, const char* name, Atom type) { // a property of it
    std::vector<unsigned long> out;
    const Atom atom = XInternAtom(display, name, True);
    Atom is = None;
    int format = 0;
    unsigned long count = 0, left = 0;
    unsigned char* data = nullptr;
    if (atom != None && XGetWindowProperty(display, window, atom, 0, 4096, False, type, &is, &format, &count, &left, &data) == Success && is == type && format == 32)
        out.assign((const unsigned long*)data, (const unsigned long*)data + count);
    if (data)
        XFree(data);
    return out;
}

static std::string manager(Display* display) { // the window manager's name
    const std::vector<unsigned long> window = longs_of(display, DefaultRootWindow(display), "_NET_SUPPORTING_WM_CHECK", XA_WINDOW);
    if (window.empty())
        return "";
    std::string out;
    int (*const before)(Display*, XErrorEvent*) = XSetErrorHandler([](Display*, XErrorEvent*) { return 0; }); // the window is gone when it crashed
    Atom is = None;
    int format = 0;
    unsigned long count = 0, left = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(display, window[0], XInternAtom(display, "_NET_WM_NAME", False), 0, 64, False, AnyPropertyType, &is, &format, &count, &left, &data) == Success && data && format == 8)
        out.assign((const char*)data, count);
    if (data)
        XFree(data);
    XSetErrorHandler(before);
    return out;
}

namespace {
    struct t_drag { // the window manager was asked to take the window
        enum e_state { none, asked, taken } state = none;
        std::chrono::steady_clock::time_point since;
        bool late = false; // the mouse still moves over the window
        bool held = false; // the mouse, from here because it wasn't taken
        int let_go = 0;    // how often the button was, once it's taken
    };
}
static t_drag last;
static bool refuses = false; // it says that it can but doesn't, like hyprland

static void send(Display* display, Window window, long direction, t_vec2 at) {
    XEvent event = {};
    event.xclient.type = ClientMessage;
    event.xclient.window = window;
    event.xclient.message_type = XInternAtom(display, "_NET_WM_MOVERESIZE", False);
    event.xclient.format = 32;
    const long data[] = { (long)at.x, (long)at.y, direction, Button1, 1 };
    std::copy(std::begin(data), std::end(data), event.xclient.data.l);
    XSendEvent(display, DefaultRootWindow(display), False, SubstructureNotifyMask | SubstructureRedirectMask, &event);
    XFlush(display);
}

static bool can_take(Display* display, bool moves) {
    using namespace celosia;
    const Atom atom = XInternAtom(display, "_NET_WM_MOVERESIZE", True);
    const std::vector<unsigned long> offered = longs_of(display, DefaultRootWindow(display), "_NET_SUPPORTED", XA_ATOM);
    if (refuses || atom == None || std::find(offered.begin(), offered.end(), atom) == offered.end())
        return false;
    if (moves && platform::resizable) {
        const std::string name = manager(display);
        for (const char* const without : { "Openbox", "Fluxbox", "IceWM", "JWM", "FVWM" }) // snapping, window::drag() has it
            if (!platform::snapping || name.starts_with(without))
                return false;
    }
    return true;
}

bool celosia_glfw::x11::drag(GLFWwindow* window, int edges, t_vec2 from) {
    using namespace celosia;
    if (glfwGetPlatform() != GLFW_PLATFORM_X11)
        return false;
    Display* const display = glfwGetX11Display();
    const Window handle = glfwGetX11Window(window);
    if (last.state == t_drag::none) {
        if (!can_take(display, !edges))
            return false;
        const bool left = edges & platform::edge_left, right = edges & platform::edge_right, top = edges & platform::edge_top, bottom = edges & platform::edge_bottom;
        XUngrabPointer(display, CurrentTime); // it can only have the mouse when nobody else does
        send(display, handle, !edges ? 8 : top ? (left ? 0 : right ? 2 : 1) : bottom ? (left ? 6 : right ? 4 : 5) : left ? 7 : 3, from); // clockwise from the top left corner
        last = { t_drag::asked, std::chrono::steady_clock::now() };
        return true;
    }
    if (last.state == t_drag::taken || !last.late)
        return true;
    // nothing came of it
    Window unused;
    int x, y;
    unsigned int buttons = 0;
    XQueryPointer(display, handle, &unused, &unused, &x, &y, &x, &y, &buttons);
    if (!(buttons & Button1Mask) || XGrabPointer(display, handle, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, None, None, CurrentTime) != GrabSuccess) { // it has it after all
        took(window);
        return true;
    }
    last = {};
    last.held = refuses = true;
    return false;
}

void celosia_glfw::x11::took(GLFWwindow* window) {
    if (last.state != t_drag::asked)
        return;
    last.state = t_drag::taken;
    XEvent up = {}; // nobody tells this window when the button goes up from now on
    up.xbutton.type = ButtonRelease;
    up.xbutton.window = glfwGetX11Window(window);
    up.xbutton.root = DefaultRootWindow(glfwGetX11Display());
    up.xbutton.time = CurrentTime;
    up.xbutton.state = Button1Mask;
    up.xbutton.button = Button1;
    up.xbutton.same_screen = True;
    XSendEvent(glfwGetX11Display(), up.xbutton.window, False, ButtonReleaseMask, &up);
    XFlush(glfwGetX11Display());
}

void celosia_glfw::x11::mouse_moved() {
    last.late |= last.state == t_drag::asked && std::chrono::steady_clock::now() - last.since > std::chrono::milliseconds(200);
}

void celosia_glfw::x11::mouse_button(GLFWwindow* window, bool down) { // the left one
    if (down || last.held) {
        if (std::exchange(last, {}).held)
            XUngrabPointer(glfwGetX11Display(), CurrentTime);
    }
    else if (last.state == t_drag::asked || last.state == t_drag::taken && ++last.let_go == 2) // the first one is from took(). it went up before the window manager was there to see it
        send(glfwGetX11Display(), glfwGetX11Window(window), 11, {});
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, waits, last);
static const celosia::ui::t_kept shared(celosia::ui::of_app, refuses);
#endif
