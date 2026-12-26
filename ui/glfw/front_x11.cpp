#include "../glfw/ui_glfw.h"
#include <algorithm>
#include <cstdlib>
#include <utility>

// the app's window comes to the front after a click on something else of the app's: a notification, its icon next to the clock, or the one that
// starts it. window managers don't let an app do that by itself, the user may be typing somewhere else

#ifdef _WIN32
#include <windows.h>

bool celosia_glfw::x11::find_pointer(t_vec2* pos) {
    POINT p;
    if (!GetCursorPos(&p))
        return false;
    *pos = t_vec2((float)p.x, (float)p.y);
    return true;
}

void celosia_glfw::x11::show(GLFWwindow* window) { glfwShowWindow(window); }
void celosia_glfw::x11::user_asked(const std::string&) {}
void celosia_glfw::x11::activate(GLFWwindow*) {}
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>

bool celosia_glfw::x11::find_pointer(t_vec2* pos) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11)
        return false;
    Window window;
    int x, y, in_x, in_y;
    unsigned int buttons;
    if (!XQueryPointer(glfwGetX11Display(), DefaultRootWindow(glfwGetX11Display()), &window, &window, &x, &y, &in_x, &in_y, &buttons))
        return false;
    *pos = t_vec2((float)x, (float)y);
    return true;
}

static std::string token; // the desktop's for that click
static bool asked = false;
static std::chrono::steady_clock::time_point since;

static void end_start(Display* display, Window window, const std::string& token) { // whoever gave the token out may show that something is starting until it's told that it did
    std::string text = "remove: ID=";
    for (const char c : token)
        text.append(c == ' ' || c == '"' || c == '\\' ? 1 : 0, '\\') += c;
    XEvent event = {};
    event.xclient.type = ClientMessage;
    event.xclient.window = window;
    event.xclient.format = 8;
    event.xclient.message_type = XInternAtom(display, "_NET_STARTUP_INFO_BEGIN", False);
    for (size_t at = 0; at <= text.size(); at += sizeof(event.xclient.data.b)) { // with the zero at its end
        std::fill(std::begin(event.xclient.data.b), std::end(event.xclient.data.b), '\0');
        text.copy(event.xclient.data.b, sizeof(event.xclient.data.b), at);
        XSendEvent(display, DefaultRootWindow(display), False, PropertyChangeMask, &event);
        event.xclient.message_type = XInternAtom(display, "_NET_STARTUP_INFO", False);
    }
}

void celosia_glfw::x11::show(GLFWwindow* window) {
    const char* const id = getenv("DESKTOP_STARTUP_ID"); // the user clicked on the app's icon, and the desktop knows its window by that
    const std::string start = id && glfwGetPlatform() == GLFW_PLATFORM_X11 ? id : "";
    unsetenv("DESKTOP_STARTUP_ID"); // it isn't for what the app starts
    Display* const display = start.empty() ? nullptr : glfwGetX11Display();
    if (display)
        XChangeProperty(display, glfwGetX11Window(window), XInternAtom(display, "_NET_STARTUP_ID", False), XInternAtom(display, "UTF8_STRING", False), 8, PropModeReplace, (const unsigned char*)start.data(), (int)start.size());
    glfwShowWindow(window);
    if (display)
        end_start(display, glfwGetX11Window(window), start);
}

void celosia_glfw::x11::user_asked(const std::string& with) {
    token = with;
    asked = true;
    since = std::chrono::steady_clock::now();
}

void celosia_glfw::x11::activate(GLFWwindow* window) {
    if (!std::exchange(asked, false) || std::chrono::steady_clock::now() - since > std::chrono::seconds(10) || glfwGetPlatform() != GLFW_PLATFORM_X11)
        return;
    Display* const display = glfwGetX11Display();
    const Window handle = glfwGetX11Window(window);
    const size_t time = token.rfind("_TIME"); // of the click
    XEvent event = {};
    event.xclient.type = ClientMessage;
    event.xclient.window = handle;
    event.xclient.message_type = XInternAtom(display, "_NET_ACTIVE_WINDOW", False);
    event.xclient.format = 32;
    event.xclient.data.l[0] = 2; // the user wants it, and not only the app
    event.xclient.data.l[1] = time == std::string::npos ? CurrentTime : (long)strtoul(token.c_str() + time + 5, nullptr, 10);
    // xfce's takes the time of the last thing that it saw instead, and what's in front may be newer than that. so it sees something
    XChangeProperty(display, handle, XInternAtom(display, "CELOSUI_ASKED", False), XA_CARDINAL, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(&event.xclient.data.l[1]), 1);
    XSendEvent(display, DefaultRootWindow(display), False, SubstructureNotifyMask | SubstructureRedirectMask, &event);
    if (!token.empty() && time != 0) // more than a time
        end_start(display, handle, token);
    XFlush(display);
}
#endif
