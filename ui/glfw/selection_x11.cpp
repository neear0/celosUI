#include "ui_glfw.h"
#include "desktop.h"
#include "listener_x11.h"
#include "selection_x11.h"

// x11 has no clipboard: whoever copied something is asked for it, each time and for the type that's needed, and what's large comes
// in parts. glfw does that for text, but then the app stands still for as long as the other program doesn't answer

#ifdef _WIN32
bool celosia_glfw::x11::copied_text(std::string&) { return false; }
void celosia_glfw::x11::copies() {}
std::string celosia_glfw::x11::selected_text() { return {}; }
void celosia_glfw::x11::selects(const std::string&) {}
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>
#include <algorithm>
#include <chrono>
#include <poll.h>
#include <utility>

using celosia_glfw::x11::t_selection;

static constexpr size_t most = 1u << 30; // bytes, nobody means to copy more than that

t_selection::t_selection(const char* name, unsigned long time) : display(XOpenDisplay(DisplayString(glfwGetX11Display()))), time(time) {
    if (!display)
        return;
    forgive(display, true);
    window = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 1, 1, 0, 0, 0);
    XSelectInput(display, window, PropertyChangeMask);
    selection = XInternAtom(display, name, False);
    property = XInternAtom(display, "CELOSUI_SELECTION", False);
}

t_selection::~t_selection() {
    if (!display)
        return;
    XCloseDisplay(display);
    forgive(display, false);
}

void t_selection::tell(unsigned long to, const char* what, const long (&data)[5]) {
    if (!display)
        return;
    XEvent event = {};
    event.type = ClientMessage;
    event.xclient.window = to;
    event.xclient.message_type = XInternAtom(display, what, False);
    event.xclient.format = 32;
    std::copy(data, data + 5, event.xclient.data.l);
    XSendEvent(display, to, False, NoEventMask, &event);
    XSync(display, False);
}

void t_selection::write(unsigned long to, const char* name, const char* type, const std::string& value) {
    if (display)
        XChangeProperty(display, to, XInternAtom(display, name, False), XInternAtom(display, type, False), 8, PropModeReplace, (const unsigned char*)value.data(), (int)value.size());
}

bool t_selection::next(void* event, float patience) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::duration<float>(patience);
    while (!XPending(display)) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
        pollfd connection = { ConnectionNumber(display), POLLIN, 0 };
        if (left <= 0 || (poll(&connection, 1, (int)left) > 0 && connection.revents & (POLLERR | POLLHUP))) {
            hangs = true;
            return false;
        }
    }
    XNextEvent(display, (XEvent*)event);
    return true;
}

bool t_selection::read(const char* type, std::string& to, float patience) {
    to.clear();
    if (!display || hangs)
        return false;
    const Atom target = XInternAtom(display, type, False), in_parts = XInternAtom(display, "INCR", False);
    XConvertSelection(display, selection, target, property, window, time);
    XEvent event;
    do
        if (!next(&event, patience))
            return false;
    while (event.type != SelectionNotify || event.xselection.target != target);
    if (event.xselection.property == None)
        return false;
    for (bool parts = false; to.size() < most;) {
        Atom is = None;
        int format = 0;
        unsigned long count = 0, left = 0;
        unsigned char* data = nullptr;
        if (XGetWindowProperty(display, window, property, 0, (long)(most / 4), True, AnyPropertyType, &is, &format, &count, &left, &data) != Success)
            return false;
        const size_t bytes = count * (format == 32 ? sizeof(long) : (size_t)format / 8);
        const bool begins = !parts && is == in_parts;
        if (data && !begins)
            to.append((const char*)data, bytes);
        if (data)
            XFree(data);
        if (!begins && (!parts || bytes == 0)) // the last part is an empty one
            return true;
        parts = true;
        do
            if (!next(&event, patience))
                return false;
        while (event.type != PropertyNotify || event.xproperty.atom != property || event.xproperty.state != PropertyNewValue);
    }
    return false;
}

std::vector<std::string> t_selection::types(float patience) {
    std::vector<std::string> out;
    std::string atoms;
    if (!read("TARGETS", atoms, patience))
        return out;
    for (size_t at = 0; at + sizeof(Atom) <= atoms.size(); at += sizeof(Atom)) {
        Atom atom;
        memcpy(&atom, atoms.data() + at, sizeof(atom));
        if (char* const name = atom != None ? XGetAtomName(display, atom) : nullptr) {
            out.push_back(name);
            XFree(name);
        }
    }
    return out;
}

static constexpr const char* clipboard_name = "CLIPBOARD", * selected_name = "PRIMARY";
static Window owner = None; // the window that has one of the two while it's this app's, glfw's own

static Window owner_of(const char* name) {
    Display* const display = glfwGetX11Display();
    return XGetSelectionOwner(display, XInternAtom(display, name, False));
}

static bool is_own(const char* name) { return owner != None && owner_of(name) == owner; }

static bool text_in(const char* name, std::string& to) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11 || is_own(name))
        return false;
    constexpr float patience = 1.f;
    t_selection clipboard(name);
    if (clipboard.read("UTF8_STRING", to, patience))
        return true;
    std::string old;
    if (clipboard.read("STRING", old, patience))
        for (const char c : old) // latin-1
            to += (unsigned char)c < 0x80 ? std::string(1, c) : std::string { (char)(0xC0 | (unsigned char)c >> 6), (char)(0x80 | ((unsigned char)c & 0x3F)) };
    return true;
}

bool celosia_glfw::x11::copied_it() { return is_own(clipboard_name); }
bool celosia_glfw::x11::copied_text(std::string& to) { return text_in(clipboard_name, to); }

void celosia_glfw::x11::copies() {
    if (glfwGetPlatform() == GLFW_PLATFORM_X11)
        owner = owner_of(clipboard_name);
}

std::string celosia_glfw::x11::selected_text() {
    std::string out;
    if (glfwGetPlatform() == GLFW_PLATFORM_X11 && desktop::preferences().middle_pastes && !text_in(selected_name, out))
        if (const char* const own = glfwGetX11SelectionString())
            out = own;
    return out;
}

void celosia_glfw::x11::selects(const std::string& text) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11)
        return;
    glfwSetX11SelectionString(text.c_str());
    owner = owner_of(selected_name);
}
#endif
