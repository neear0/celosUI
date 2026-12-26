#include "../glfw/ui_glfw.h"

// what glfw can't do on x11: placing the window in one go, a window that belongs to another one, and the desktop blurred
// behind it by the compositor. kwin blurs the parts of a window listed in its _KDE_NET_WM_BLUR_BEHIND_REGION property (x, y,
// width, height per rectangle, none at all = the whole window) and shows it can by putting the same property on the root
// window. the window needs an alpha channel for any of it to show, see external/glfw_patch/patch.cmake

#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

bool celosia_glfw::x11::blur_supported(GLFWwindow*) {
    return false;
}

void celosia_glfw::x11::set_blur(GLFWwindow*, bool, float) {}
void* celosia_glfw::x11::handle(GLFWwindow* window) { return glfwGetWin32Window(window); }
bool celosia_glfw::x11::place(GLFWwindow*, t_rect) { return false; }
bool celosia_glfw::x11::map(GLFWwindow*) { return false; }
void celosia_glfw::x11::keep_above(GLFWwindow*, GLFWwindow*) {}
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>

void* celosia_glfw::x11::handle(GLFWwindow* window) {
    return glfwGetPlatform() == GLFW_PLATFORM_X11 ? (void*)(uintptr_t)glfwGetX11Window(window) : nullptr;
}

bool celosia_glfw::x11::place(GLFWwindow* window, t_rect rect) { // glfw can only do one after the other, the window would jump when its left or top edge is pulled
    if (glfwGetPlatform() != GLFW_PLATFORM_X11)
        return false;
    XMoveResizeWindow(glfwGetX11Display(), glfwGetX11Window(window), (int)rect.min.x, (int)rect.min.y, (unsigned int)rect.width(), (unsigned int)rect.height());
    XFlush(glfwGetX11Display());
    return true;
}

bool celosia_glfw::x11::map(GLFWwindow* window) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11)
        return false;
    XMapWindow(glfwGetX11Display(), glfwGetX11Window(window));
    XFlush(glfwGetX11Display());
    return true;
}

void celosia_glfw::x11::keep_above(GLFWwindow* window, GLFWwindow* other) {
    if (glfwGetPlatform() == GLFW_PLATFORM_X11)
        XSetTransientForHint(glfwGetX11Display(), glfwGetX11Window(window), glfwGetX11Window(other));
}

std::vector<t_rect> celosia_glfw::x11::rows_of(const t_rect& rect, int radius) { // they stay inside of the curve
    std::vector<t_rect> out;
    radius = smaller(radius, (int)smaller(rect.width(), rect.height()) / 2);
    for (int y = 0; y < radius; y++) {
        const float dy = radius - y - 0.5f, inset = ceilf(radius - sqrtf(radius * radius - dy * dy));
        out.emplace_back(rect.min.x + inset, rect.min.y + y, rect.max.x - inset, rect.min.y + y + 1.f);
        out.emplace_back(rect.min.x + inset, rect.max.y - 1.f - y, rect.max.x - inset, rect.max.y - y);
    }
    out.emplace_back(rect.min.x, rect.min.y + radius, rect.max.x, rect.max.y - radius);
    return out;
}

static Atom blur_atom(Display* display, bool create) {
    return XInternAtom(display, "_KDE_NET_WM_BLUR_BEHIND_REGION", create ? False : True);
}

bool celosia_glfw::x11::blur_supported(GLFWwindow* window) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11 || !glfwGetWindowAttrib(window, GLFW_TRANSPARENT_FRAMEBUFFER)) // no alpha channel or no compositor
        return false;

    Display* display = glfwGetX11Display();
    const Atom atom = blur_atom(display, false);
    if (atom == None) // nobody ever named it, so kwin isn't running
        return false;

    int count = 0;
    Atom* properties = XListProperties(display, DefaultRootWindow(display), &count);
    bool found = false;
    for (int i = 0; i < count && !found; i++)
        found = properties[i] == atom;
    if (properties)
        XFree(properties);
    return found;
}

void celosia_glfw::x11::set_blur(GLFWwindow* window, bool enabled, float rounding) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11)
        return;

    Display* display = glfwGetX11Display();
    const Window handle = glfwGetX11Window(window);
    const Atom atom = blur_atom(display, enabled);
    if (atom == None) // never named, so the window can't have the property
        return;
    if (!enabled) {
        XDeleteProperty(display, handle, atom);
        XFlush(display);
        return;
    }

    int width, height;
    glfwGetWindowSize(window, &width, &height);
    std::vector<long> region; // xlib wants format 32 properties as longs
    if (rounding >= 1.f)
        for (const t_rect& row : rows_of(t_rect(0.f, 0.f, (float)width, (float)height), (int)rounding))
            region.insert(region.end(), { (long)row.min.x, (long)row.min.y, (long)row.width(), (long)row.height() });

    const long whole_window = 0; // the property needs some data to point at even when it's empty
    XChangeProperty(display, handle, atom, XA_CARDINAL, 32, PropModeReplace,
        (const unsigned char*)(region.empty() ? &whole_window : region.data()), (int)region.size());
    XFlush(display);
}
#endif
