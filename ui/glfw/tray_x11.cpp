#include "tray.h"

// the icon next to the clock in panels that don't know d-bus, or in small ones: i3bar, polybar, tint2, trayer. whoever has room for icons
// owns a selection of x11's, and is told of a window that it takes into its own. a thread with a connection of its own looks after
// that one, it's asked for its picture whenever the panel feels like it

using namespace celosia;

#ifdef _WIN32
void celosia_glfw::tray::dock(const t_look&) {}
void celosia_glfw::tray::undock() {}
#else
#include "listener_x11.h"
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <bit>
#include <chrono>
#include <mutex>
#include <optional>

using celosia_glfw::tray::t_look;
using t_clock = std::chrono::steady_clock;

static std::mutex& guard = *new std::mutex; // of the next ones
static t_look& wanted = *new t_look;
static std::unique_ptr<celosia_glfw::x11::t_listener>& listener = *new std::unique_ptr<celosia_glfw::x11::t_listener>;

namespace {
    class t_dock { // all of it is for the listener's thread
    public:
        explicit t_dock(Display* display);
        ~t_dock() { leave(); }
        int hears(XEvent* event);
    private:
        void find_panel();
        void enter();
        void leave();
        unsigned long said(const char* name, Atom type);
        void take(XEvent& event);
        void take_click(const XButtonEvent& click);
        t_rect place() const; // on the screen
        void ask_for_room();
        void paint();
        void hide_tip();
        Atom atom(const char* name) const { return XInternAtom(display, name, False); }

        Display* const display;
        const Window root;
        const Atom room; // the selection that says who has room for icons
        t_look look;
        Window panel = None, window = None; // its window, and the icon's
        Colormap colormap = None;
        Visual* visual = nullptr;
        int depth = 0, width = 0, height = 0;
        bool embedded = false, upright = false; // the panel has its icons one under the other
        platform::t_icon icon; // as large as it's drawn
        int side = 0;          // what it was made for, 0 for none
        std::optional<t_clock::time_point> came; // when the mouse did, until it's told what the icon is
        bool tells = false;
    };
}

static constexpr auto rests_for = std::chrono::milliseconds(500);
static constexpr int usual_size = 22; // of an icon in a panel

t_dock::t_dock(Display* display) : display(display), root(DefaultRootWindow(display)), room(XInternAtom(display, ("_NET_SYSTEM_TRAY_S" + std::to_string(DefaultScreen(display))).c_str(), False)) {
    XSelectInput(display, root, StructureNotifyMask); // a panel that starts says so there
}

int t_dock::hears(XEvent* event) {
    if (event) {
        take(*event);
        return 0;
    }
    t_look now;
    {
        const std::lock_guard lock(guard);
        now = wanted;
    }
    if (now != look) {
        look = now;
        side = 0;
        if (!look)
            leave();
        else if (window == None)
            find_panel();
        else
            paint();
    }
    if (!came)
        return -1;
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(*came + rests_for - t_clock::now()).count() + 1;
    if (left > 0)
        return (int)left;
    came.reset();
    tells = true;
    ui::call([at = place()] { celosia_glfw::tray::open_tip(at); });
    return -1;
}

void t_dock::find_panel() {
    leave();
    XGrabServer(display); // or it may go in between
    panel = XGetSelectionOwner(display, room);
    if (panel != None)
        XSelectInput(display, panel, StructureNotifyMask);
    XUngrabServer(display);
    if (panel != None && look)
        enter();
}

unsigned long t_dock::said(const char* name, Atom type) { // by the panel, about itself. 0 when it isn't
    Atom is = None;
    int format = 0;
    unsigned long length = 0, left = 0, out = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(display, panel, atom(name), 0, 1, False, type, &is, &format, &length, &left, &data) == Success && data && format == 32 && length == 1)
        out = *(const unsigned long*)data;
    if (data)
        XFree(data);
    return out;
}

void t_dock::enter() {
    visual = DefaultVisual(display, DefaultScreen(display));
    depth = DefaultDepth(display, DefaultScreen(display));
    upright = said("_NET_SYSTEM_TRAY_ORIENTATION", XA_CARDINAL) == 1;
    XVisualInfo like = {};
    like.visualid = said("_NET_SYSTEM_TRAY_VISUAL", XA_VISUALID); // the kind of window it takes, one with an alpha when it can
    int count = 0;
    if (XVisualInfo* const found = like.visualid ? XGetVisualInfo(display, VisualIDMask, &like, &count) : nullptr) {
        if (found->c_class == TrueColor) {
            visual = found->visual;
            depth = found->depth;
        }
        XFree(found);
    }

    XSetWindowAttributes how = {};
    how.colormap = colormap = XCreateColormap(display, root, visual, AllocNone);
    how.event_mask = StructureNotifyMask | ExposureMask | ButtonPressMask | ButtonReleaseMask | EnterWindowMask | LeaveWindowMask;
    width = height = usual_size; // the panel makes it as large as it wants
    window = XCreateWindow(display, root, 0, 0, width, height, 0, depth, InputOutput, visual, CWColormap | CWEventMask | CWBackPixel | CWBorderPixel, &how);
    const std::string id = platform::id_of_app(), name = platform::name_of_app();
    XClassHint of = { const_cast<char*>(id.c_str()), const_cast<char*>(id.c_str()) };
    XSetClassHint(display, window, &of);
    XChangeProperty(display, window, atom("_NET_WM_NAME"), atom("UTF8_STRING"), 8, PropModeReplace, (const unsigned char*)name.data(), (int)name.size());
    ask_for_room();
    const long about[] = { 0, 1 }; // the version, and that it wants to be seen
    XChangeProperty(display, window, atom("_XEMBED_INFO"), atom("_XEMBED_INFO"), 32, PropModeReplace, (const unsigned char*)about, 2);

    XEvent asks = {};
    asks.xclient.type = ClientMessage;
    asks.xclient.window = panel;
    asks.xclient.message_type = atom("_NET_SYSTEM_TRAY_OPCODE");
    asks.xclient.format = 32;
    asks.xclient.data.l[2] = (long)window; // before it are the time and 0, which is to take it in
    XSendEvent(display, panel, False, NoEventMask, &asks);
}

void t_dock::leave() {
    hide_tip();
    if (window != None) {
        XDestroyWindow(display, window);
        XFreeColormap(display, colormap);
    }
    window = panel = colormap = None;
    if (std::exchange(embedded, false))
        celosia_glfw::tray::docked(false);
    XFlush(display);
}

void t_dock::take(XEvent& event) {
    if (event.type == ClientMessage && event.xclient.window == root && event.xclient.message_type == atom("MANAGER") && event.xclient.format == 32 && (Atom)event.xclient.data.l[1] == room)
        return find_panel();
    if (event.type == DestroyNotify && (event.xdestroywindow.window == panel || event.xdestroywindow.window == window))
        return find_panel(); // mostly there's none yet, the next one says so
    if (window == None || event.xany.window != window)
        return;
    switch (event.type) {
    case ReparentNotify: {
        const Window now = event.xreparent.parent;
        if (now == root) // it was thrown out
            return embedded ? leave() : void();
        XWindowAttributes its = {};
        if (depth != 32 && XGetWindowAttributes(display, now, &its) && its.depth == depth)
            XSetWindowBackgroundPixmap(display, window, ParentRelative); // the panel's goes on behind the icon
        embedded = true;
        celosia_glfw::tray::docked(true);
        paint();
        break;
    }
    case ConfigureNotify:
        if (event.xconfigure.width == width && event.xconfigure.height == height)
            break;
        width = event.xconfigure.width;
        height = event.xconfigure.height;
        ask_for_room();
        paint();
        break;
    case Expose:
        if (event.xexpose.count == 0)
            paint();
        break;
    case EnterNotify:
        came = t_clock::now();
        break;
    case LeaveNotify:
    case ButtonPress:
        hide_tip();
        break;
    case ButtonRelease:
        take_click(event.xbutton);
        break;
    }
}

void t_dock::ask_for_room() { // as wide as the panel is high. some give it as much as it asks for, and the rest don't care
    XSizeHints least = {};
    least.flags = PMinSize;
    least.min_width = upright ? smaller(width, usual_size) : height;
    least.min_height = upright ? width : smaller(height, usual_size);
    XSetWMNormalHints(display, window, &least);
}

void t_dock::hide_tip() {
    came.reset();
    if (std::exchange(tells, false))
        ui::call([] { celosia_glfw::tray::close_tip(); });
}

void t_dock::take_click(const XButtonEvent& click) {
    if ((click.button != Button1 && click.button != Button3) || click.x < 0 || click.y < 0 || click.x >= width || click.y >= height)
        return;
    celosia_glfw::tray::clicked_with("_TIME" + std::to_string(click.time));
    if (click.button == Button1)
        platform::tray_clicked();
    else
        ui::call([at = place()] { celosia_glfw::tray::open_menu(at); });
}

t_rect t_dock::place() const {
    int x = 0, y = 0;
    Window child;
    XTranslateCoordinates(display, window, root, 0, 0, &x, &y, &child);
    return t_rect((float)x, (float)y, (float)(x + width), (float)(y + height));
}

static platform::t_icon no_icon() { // a dot, for an app without one
    platform::t_icon out(std::vector<unsigned char>(32 * 32 * 4, 150), 32, 32);
    for (int i = 0; i < 32 * 32; i++) {
        const float x = (float)(i % 32) - 15.5f, y = (float)(i / 32) - 15.5f;
        out.rgba[(size_t)i * 4 + 3] = (unsigned char)(saturate(12.f - std::sqrt(x * x + y * y)) * 255.f);
    }
    return out;
}

void t_dock::paint() {
    if (!embedded || !look)
        return;
    if (side != smaller(width, height)) {
        side = smaller(width, height);
        icon = (look->icon.rgba.empty() ? no_icon() : look->icon).sized(side);
    }
    if (icon.width <= 0)
        return;
    XClearWindow(display, window);
    const int x = (width - icon.width) / 2, y = (height - icon.height) / 2;
    XImage* to = nullptr;
    if (depth != 32) // over what the panel has there
        to = XGetImage(display, window, x, y, icon.width, icon.height, AllPlanes, ZPixmap);
    if (!to) {
        to = XCreateImage(display, visual, depth, ZPixmap, 0, nullptr, icon.width, icon.height, 32, 0);
        if (!to)
            return;
        to->data = (char*)calloc((size_t)to->bytes_per_line, (size_t)icon.height);
    }
    const unsigned long masks[] = { visual->red_mask, visual->green_mask, visual->blue_mask };
    for (int v = 0; v < icon.height; v++)
        for (int u = 0; u < icon.width; u++) {
            const unsigned char* const pixel = &icon.rgba[((size_t)v * icon.width + u) * 4];
            const unsigned long under = XGetPixel(to, u, v), alpha = pixel[3];
            unsigned long out = depth == 32 ? alpha << 24 : 0;
            for (int c = 0; c < 3; c++) {
                const int shift = std::countr_zero(masks[c]);
                const unsigned long most = masks[c] >> shift, there = (under & masks[c]) >> shift;
                out |= ((pixel[c] * most / 255 * alpha + there * (255 - alpha) + 127) / 255) << shift;
            }
            XPutPixel(to, u, v, out);
        }
    const GC gc = XCreateGC(display, window, 0, nullptr);
    XPutImage(display, window, gc, to, 0, 0, x, y, icon.width, icon.height);
    XFreeGC(display, gc);
    XDestroyImage(to);
}

void celosia_glfw::tray::dock(const t_look& look) {
    const std::lock_guard lock(guard);
    if (wanted == look)
        return;
    wanted = look;
    if (listener)
        listener->poke();
    else if (look)
        listener = std::make_unique<celosia_glfw::x11::t_listener>([dock = std::shared_ptr<t_dock>()](Display* display, XEvent* event) mutable {
            if (!dock)
                dock = std::make_shared<t_dock>(display);
            return dock->hears(event);
        });
}

void celosia_glfw::tray::undock() {
    std::unique_ptr<celosia_glfw::x11::t_listener> ends;
    {
        const std::lock_guard lock(guard);
        wanted = nullptr;
        ends = std::move(listener);
    }
}
#endif
