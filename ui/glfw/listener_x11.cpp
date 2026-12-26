#ifndef _WIN32
#include "listener_x11.h"
#include "ui_glfw.h"
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <map>
#include <mutex>
#include <poll.h>
#include <unistd.h>

using celosia_glfw::x11::t_listener;

// the other program's window is gone when it crashed. xlib ends this one as well then, unless there's somebody who says that it's fine
static std::mutex& guard = *new std::mutex; // a thread may still be there when the app ends
static std::map<Display*, int>& own = *new std::map<Display*, int>; // the connections of all of them, and what went wrong there
static int (*others)(Display*, XErrorEvent*) = nullptr;

static int on_error(Display* display, XErrorEvent* error) {
    {
        const std::lock_guard lock(guard);
        if (const auto it = own.find(display); it != own.end()) {
            it->second++;
            return 0;
        }
    }
    return others ? others(display, error) : 0;
}

void celosia_glfw::x11::forgive(Display* display, bool now) {
    static const bool listens = (others = XSetErrorHandler(on_error), true);
    (void)listens;
    const std::lock_guard lock(guard);
    if (now)
        own[display] = 0;
    else
        own.erase(display);
}

int celosia_glfw::x11::forgiven(Display* display) {
    XSync(display, False); // they come in later
    const std::lock_guard lock(guard);
    const auto it = own.find(display);
    return it != own.end() ? it->second : 0;
}

t_listener::t_listener(t_hears hears) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11 || pipe(wakes) != 0)
        return;
    if (Display* const display = XOpenDisplay(DisplayString(glfwGetX11Display())))
        thread = std::thread([this, display, hears = std::move(hears)]() mutable { run(display, std::move(hears)); });
}

t_listener::~t_listener() {
    ends = true;
    poke();
    if (thread.joinable())
        thread.join();
    for (const int end : wakes)
        if (end != -1)
            close(end);
}

void t_listener::poke() {
    if (wakes[1] != -1)
        (void)!write(wakes[1], "", 1);
}

void t_listener::run(Display* display, t_hears hears) {
    forgive(display, true);
    while (true) {
        const int waits = hears(display, nullptr);
        if (XPending(display)) { // it may have asked for something, and read them along with the answer
            XEvent event;
            XNextEvent(display, &event);
            hears(display, &event);
            continue;
        }
        pollfd from[] = { { ConnectionNumber(display), POLLIN, 0 }, { wakes[0], POLLIN, 0 } };
        poll(from, 2, waits);
        char pokes[16];
        if (ends || from[0].revents & (POLLERR | POLLHUP) || (from[1].revents & POLLIN && read(wakes[0], pokes, sizeof(pokes)) < 0)) // or the screen is gone
            break;
    }
    hears = nullptr;
    XCloseDisplay(display);
    forgive(display, false);
}
#endif
