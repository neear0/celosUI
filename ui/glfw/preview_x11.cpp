#include "../glfw/ui_glfw.h"

// platform::show_preview() on x11: a window of its own that the window manager leaves alone. a compositor makes it see-through,
// without one only its border is left of it. most desktops keep such a window over all others, so what would be over the app's
// window is cut out of it

#ifdef _WIN32
void celosia_glfw::x11::show_preview(const celosia::platform::t_preview&, const ImRect&) {}
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>

using celosia::platform::t_preview;

static Window window = None;
static Colormap colormap = None;
static bool composited = false;
static t_preview shown;
static ImRect cut_out;

static void remove(Display* display) {
    if (window != None)
        XDestroyWindow(display, window);
    if (colormap != None)
        XFreeColormap(display, colormap);
    window = colormap = None;
}

static void draw(Display* display, const t_preview& preview, int width, int height) { // as the window's background, the server keeps that on screen
    int corner = 0;
    const std::vector<uint32_t> pixels = celosia::platform::preview_corners(preview, &corner);
    const int size = corner * 2 + 1;
    const Pixmap picture = XCreatePixmap(display, window, width, height, 32);
    const GC gc = XCreateGC(display, picture, 0, nullptr);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) { // the ones in the middle are as long as it takes
            XSetForeground(display, gc, pixels[(size_t)y * size + x]);
            XFillRectangle(display, picture, gc, x > corner ? width - size + x : x, y > corner ? height - size + y : y, x == corner ? width - corner * 2 : 1, y == corner ? height - corner * 2 : 1);
        }
    XSetWindowBackgroundPixmap(display, window, picture);
    XFreeGC(display, gc);
    XFreePixmap(display, picture);
}

static void create(Display* display, const t_preview& preview) {
    const int screen = DefaultScreen(display);
    const Window root = RootWindow(display, screen);
    const int width = ImMax((int)preview.rect.GetWidth(), 1), height = ImMax((int)preview.rect.GetHeight(), 1);
    XVisualInfo visual = {};
    XSetWindowAttributes attributes = {};
    attributes.override_redirect = True;
    unsigned long set = CWOverrideRedirect | CWBorderPixel | CWColormap;
    if (composited && XMatchVisualInfo(display, screen, 32, TrueColor, &visual))
        attributes.colormap = colormap = XCreateColormap(display, root, visual.visual, AllocNone);
    else {
        composited = false;
        const ImVec4 color = ImGui::ColorConvertU32ToFloat4(preview.border);
        XColor nearest = {};
        nearest.red = (unsigned short)(color.x * 65535.f);
        nearest.green = (unsigned short)(color.y * 65535.f);
        nearest.blue = (unsigned short)(color.z * 65535.f);
        XAllocColor(display, DefaultColormap(display, screen), &nearest);
        attributes.colormap = DefaultColormap(display, screen);
        attributes.background_pixel = nearest.pixel;
        set |= CWBackPixel;
    }
    window = XCreateWindow(display, root, (int)preview.rect.Min.x, (int)preview.rect.Min.y, width, height, 0, composited ? 32 : CopyFromParent, InputOutput,
        composited ? visual.visual : CopyFromParent, set, &attributes);
    XShapeCombineRectangles(display, window, ShapeInput, 0, 0, nullptr, 0, ShapeSet, Unsorted); // the mouse goes through
    const Atom type = XInternAtom(display, "_NET_WM_WINDOW_TYPE_DND", False); // the closest there is, compositors leave out the shadow then
    XChangeProperty(display, window, XInternAtom(display, "_NET_WM_WINDOW_TYPE", False), XA_ATOM, 32, PropModeReplace, (const unsigned char*)&type, 1);
    if (composited)
        draw(display, preview, width, height);
}

static void cut(Display* display, const t_preview& preview, const ImRect& hole) {
    std::vector<XRectangle> left;
    const auto add = [&](float x0, float y0, float x1, float y1) {
        if (x1 > x0 && y1 > y0)
            left.push_back({ (short)(x0 - preview.rect.Min.x), (short)(y0 - preview.rect.Min.y), (unsigned short)(x1 - x0), (unsigned short)(y1 - y0) });
    };
    const auto add_around_hole = [&](const ImRect& part) {
        if (!part.Overlaps(hole))
            return add(part.Min.x, part.Min.y, part.Max.x, part.Max.y);
        const float top = ImMax(part.Min.y, hole.Min.y), bottom = ImMin(part.Max.y, hole.Max.y);
        add(part.Min.x, part.Min.y, part.Max.x, top);
        add(part.Min.x, top, hole.Min.x, bottom);
        add(hole.Max.x, top, part.Max.x, bottom);
        add(part.Min.x, bottom, part.Max.x, part.Max.y);
    };
    const ImRect& all = preview.rect;
    if (composited)
        add_around_hole(all);
    else {
        const float border = ImMax(preview.border_size, 1.f);
        add_around_hole(ImRect(all.Min.x, all.Min.y, all.Max.x, all.Min.y + border));
        add_around_hole(ImRect(all.Min.x, all.Max.y - border, all.Max.x, all.Max.y));
        add_around_hole(ImRect(all.Min.x, all.Min.y + border, all.Min.x + border, all.Max.y - border));
        add_around_hole(ImRect(all.Max.x - border, all.Min.y + border, all.Max.x, all.Max.y - border));
    }
    XShapeCombineRectangles(display, window, ShapeBounding, 0, 0, left.data(), (int)left.size(), ShapeSet, Unsorted);
}

void celosia_glfw::x11::show_preview(const t_preview& preview, const ImRect& over) {
    int event, error;
    if (glfwGetPlatform() != GLFW_PLATFORM_X11 || !XShapeQueryExtension(glfwGetX11Display(), &event, &error))
        return;
    Display* display = glfwGetX11Display();
    if (shown.opacity <= 0.f && preview.opacity > 0.f) { // it's new
        const std::string manager = "_NET_WM_CM_S" + std::to_string(DefaultScreen(display));
        composited = XGetSelectionOwner(display, XInternAtom(display, manager.c_str(), False)) != None;
    }
    const bool visible = preview.opacity > (composited ? 0.f : 0.5f); // only a compositor can fade it
    if (!visible || !preview.same_picture(shown))
        remove(display);
    const bool made = visible && window == None;
    if (made)
        create(display, preview);
    if (visible && composited && (made || preview.opacity != shown.opacity)) {
        const unsigned long opacity = (unsigned long)(0xffffffffu * (double)preview.opacity);
        XChangeProperty(display, window, XInternAtom(display, "_NET_WM_WINDOW_OPACITY", False), XA_CARDINAL, 32, PropModeReplace, (const unsigned char*)&opacity, 1);
    }
    if (visible && (made || over.Min != cut_out.Min || over.Max != cut_out.Max))
        cut(display, preview, over);
    if (made)
        XMapRaised(display, window);
    XFlush(display);
    shown = preview;
    cut_out = over;
}
#endif
