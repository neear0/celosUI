#include "../glfw/ui_glfw.h"

// how far the fingers go on a touchpad. glfw only has the clicks of a wheel that the x server makes of it, one for every 15 pixels
// they go, so what they scroll would move in steps. the server tells the rest to who asks for it (xinput 2), and how far a fine wheel
// turned as well. while the mouse is over one of the app's windows this does, and leaves out the clicks that come with it

#ifdef _WIN32
void celosia_glfw::x11::wheel_over(GLFWwindow*) {}
void celosia_glfw::x11::wheel_left(GLFWwindow*) {}
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/extensions/XInput2.h>
#include <cstring>
#include <dlfcn.h>

namespace {
    struct t_functions { // loaded like glfw does, an app starts without the library too
        decltype(&XIQueryVersion) version = nullptr;
        decltype(&XISelectEvents) select = nullptr;
        decltype(&XIQueryDevice) query = nullptr;
        decltype(&XIFreeDeviceInfo) free = nullptr;
        decltype(&XIListProperties) properties = nullptr;
    };
    struct t_axis { // of a device, what it counts in one direction
        int number = -1;
        double notch = 0.0; // so much of it is one
        double of(const XIValuatorState& values) const; // how many it went, towards the user or to the right. 0 when it isn't in there
        bool in(const XIValuatorState& values) const { return number >= 0 && number < values.mask_len * 8 && XIMaskIsSet(values.mask, number); }
    };
    struct t_device {
        int id = 0;
        t_axis down, right;
        bool touchpad = false; // that's what it is, it has nothing else
        bool wayland = false;  // all the ones of a wayland session together, one notch is 10 pixels of the fingers there and not 15
        Time fingers = 0;      // when they moved on it
    };
    struct t_moved { // by the fingers
        Time time;
        t_vec2 by; // notches, x is to the side
    };
}
static t_functions xi;
static int opcode = 0;          // the extension's, 0 without it
static Display* display = nullptr; // where that is
static GLFWwindow* over = nullptr; // the mouse is
static std::vector<t_device> devices; // the ones that scrolled since it came there
static std::vector<t_moved> moved;    // in the last tenth of a second
static Time clicked = 0;              // the clicks of that time are counted already

double t_axis::of(const XIValuatorState& values) const {
    if (!in(values))
        return 0.0;
    int before = 0; // only those that are there have a value
    for (int i = 0; i < number; i++)
        before += XIMaskIsSet(values.mask, i) != 0;
    return values.values[before] / notch;
}

static bool load(Display* there) {
    if (display == there)
        return opcode != 0;
    display = there;
    opcode = 0;
    void* const library = dlopen("libXi.so.6", RTLD_LAZY | RTLD_LOCAL);
    if (!library)
        return false;
    const auto find = [library](auto& function, const char* name) { return (function = (std::remove_reference_t<decltype(function)>)dlsym(library, name)) != nullptr; };
    int code = 0, unused = 0, major = 2, minor = 0; // the version glfw asked for, only the first one counts
    if (find(xi.version, "XIQueryVersion") && find(xi.select, "XISelectEvents") && find(xi.query, "XIQueryDevice") && find(xi.free, "XIFreeDeviceInfo") && find(xi.properties, "XIListProperties")
        && XQueryExtension(display, "XInputExtension", &code, &unused, &unused) && xi.version(display, &major, &minor) == Success)
        opcode = code;
    return opcode != 0;
}

static void ask(bool on) {
    unsigned char kinds[XIMaskLen(XI_RawMotion)] = {};
    if (on)
        XISetMask(kinds, XI_RawMotion);
    XIEventMask mask = { XIAllMasterDevices, sizeof(kinds), kinds };
    xi.select(display, DefaultRootWindow(display), &mask, 1);
}

static t_device& device_of(int id) {
    for (t_device& known : devices)
        if (known.id == id)
            return known;
    t_device& device = devices.emplace_back();
    device.id = id;
    int (*const before)(Display*, XErrorEvent*) = XSetErrorHandler([](Display*, XErrorEvent*) { return 0; }); // it may have been pulled out since
    int count = 0;
    if (XIDeviceInfo* const info = xi.query(display, id, &count)) {
        for (int i = 0; i < info->num_classes; i++)
            if (info->classes[i]->type == XIScrollClass) {
                const XIScrollClassInfo& scrolls = *(const XIScrollClassInfo*)info->classes[i];
                if (scrolls.increment != 0.0)
                    (scrolls.scroll_type == XIScrollTypeVertical ? device.down : device.right) = { scrolls.number, scrolls.increment };
            }
        device.wayland = strncmp(info->name, "xwayland-", 9) == 0;
        xi.free(info);
    }
    if (Atom* const properties = xi.properties(display, id, &count)) { // only touchpads have those of its two drivers
        const Atom of_touchpads[] = { XInternAtom(display, "libinput Tapping Enabled", True), XInternAtom(display, "Synaptics Off", True) };
        for (int i = 0; i < count; i++)
            device.touchpad |= properties[i] == of_touchpads[0] || properties[i] == of_touchpads[1];
        XFree(properties);
    }
    XSetErrorHandler(before);
    return device;
}

static t_vec2 speed(Time lifted) { // of the fingers, in notches a second. none when they rested before they were lifted
    if (moved.empty() || lifted - moved.back().time > 50)
        return {};
    const Time from = moved.front().time, to = moved.back().time;
    t_vec2 way;
    for (const t_moved& step : moved)
        if (step.time != from) // that one says how far it had gone when it begins
            way += step.by;
    return to > from ? way * (1000.f / (float)(to - from)) : t_vec2();
}

static bool of_wheel(double notches) { // they turn by whole ones, or by some 120ths. fingers don't go by even numbers
    const double parts = fabs(notches) * 120.0;
    return parts - std::floor(parts + 0.5) < 0.001 && parts - std::floor(parts + 0.5) > -0.001;
}

static bool scrolled(const XEvent* event) {
    XGenericEventCookie cookie = event->xcookie;
    if (!over || cookie.extension != opcode || cookie.evtype != XI_RawMotion || !XGetEventData(display, &cookie))
        return false;
    const XIRawEvent& raw = *(const XIRawEvent*)cookie.data;
    bool scrolls = false; // the first two axes are the mouse's
    for (int i = 2; i < raw.valuators.mask_len * 8; i++)
        scrolls |= XIMaskIsSet(raw.valuators.mask, i) != 0;
    if (scrolls) {
        t_device& device = device_of(raw.sourceid);
        if (device.down.in(raw.valuators) || device.right.in(raw.valuators)) {
            const double down = device.down.of(raw.valuators), right = device.right.of(raw.valuators);
            const float of_ours = device.wayland ? 0.2f : 0.3f; // so many of our notches is one of the fingers', what they scroll goes 2 or 3 times as far as they do
            if (device.touchpad || !of_wheel(down) || !of_wheel(right))
                device.fingers = raw.time;
            const bool fingers = device.fingers != 0 && raw.time - device.fingers < 500; // some of theirs are even by chance
            const celosia::ui::meanwhile in((celosia::ui::t_state*)glfwGetWindowUserPointer(over));
            celosia::windows::happened();
            clicked = raw.time;
            if (down == 0.0 && right == 0.0) { // they were lifted
                const t_vec2 push = speed(raw.time) * of_ours;
                if (fingers)
                    celosia::input::add_fingers_up(push.y, push.x);
                moved.clear();
            }
            else if (fingers) {
                std::erase_if(moved, [&](const t_moved& step) { return raw.time - step.time > 100; });
                moved.push_back({ raw.time, t_vec2((float)-right, (float)-down) });
                celosia::input::add_fingers((float)-down * of_ours, (float)-right * of_ours);
            }
            else
                celosia::input::add_wheel((float)-down, (float)-right);
        }
    }
    XFreeEventData(display, &cookie);
    return true;
}

static bool wheel_event(const XEvent* event) {
    if (event->type == GenericEvent)
        return scrolled(event);
    return (event->type == ButtonPress || event->type == ButtonRelease) && event->xbutton.button >= 4 && event->xbutton.button <= 7 && clicked != 0 && event->xbutton.time == clicked;
}

void celosia_glfw::x11::wheel_over(GLFWwindow* window) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11 || !listen() || !load(glfwGetX11Display()))
        return;
    wheel = [](const void* event) { return wheel_event((const XEvent*)event); };
    if (!over)
        ask(true);
    over = window;
    devices.clear(); // others may be there by now, with the same numbers
    moved.clear();
}

void celosia_glfw::x11::wheel_left(GLFWwindow* window) {
    if (over != window || !over)
        return;
    ask(false);
    over = nullptr;
}
#endif
