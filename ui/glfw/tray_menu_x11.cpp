#include "tray.h"

// the menu and the tip of an icon in an older panel. each is a window of the app's that the window manager leaves alone. the menu's is as
// large as the monitor, so in there it's a menu like any other: others open next to it, and a click elsewhere closes it. on the screen
// there's only as much of the window as they cover

#ifdef _WIN32
void celosia_glfw::tray::open_menu(const t_rect&) {}
void celosia_glfw::tray::open_tip(const t_rect&) {}
void celosia_glfw::tray::close_tip() {}
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>
#include <X11/extensions/shape.h>

using namespace celosia;

static const char* const menu_window = "##menu of the tray", * const tip_window = "##tip of the tray";
static t_rect opened_at;     // the icon, on the screen
static bool opening = false; // the next frame is the menu's first one
static bool holds = false;   // the mouse and the keyboard are its own, wherever they are
static int tries = 0;        // to get them
static bool composited = false;
static std::vector<t_rect> covered, covered_before;

static void set_property(Window window, const char* name, Atom type, unsigned long value) {
    Display* const display = glfwGetX11Display();
    XChangeProperty(display, window, XInternAtom(display, name, False), type, 32, PropModeReplace, (const unsigned char*)&value, 1);
}

static bool prepare(GLFWwindow* window) { // one of the app's, before it's shown
    const bool menu = windows::name() == menu_window;
    if (!menu && windows::name() != tip_window)
        return false;
    glfwSetWindowAttrib(window, GLFW_FOCUS_ON_SHOW, GLFW_FALSE); // nobody would give it back
    Display* const display = glfwGetX11Display();
    const Window handle = glfwGetX11Window(window);
    XSetWindowAttributes how = {};
    how.override_redirect = True;
    XChangeWindowAttributes(display, handle, CWOverrideRedirect, &how);
    set_property(handle, "_NET_WM_WINDOW_TYPE", XA_ATOM, XInternAtom(display, menu ? "_NET_WM_WINDOW_TYPE_POPUP_MENU" : "_NET_WM_WINDOW_TYPE_TOOLTIP", False));
    set_property(handle, "_COMPTON_SHADOW", XA_CARDINAL, 0); // picom's would be around all of the window
    for (const int kind : { ShapeBounding, ShapeInput }) // nothing of it is there yet, and the mouse goes through a tip
        XShapeCombineRectangles(display, handle, kind, 0, 0, nullptr, 0, ShapeSet, Unsorted);
    if (menu)
        XShapeCombineMask(display, handle, ShapeInput, 0, 0, None, ShapeSet);
    XRaiseWindow(display, handle);
    composited = XGetSelectionOwner(display, XInternAtom(display, ("_NET_WM_CM_S" + std::to_string(DefaultScreen(display))).c_str(), False)) != None;
    return true;
}

static t_vec4 no_glass() { // the color of a popup over the app's background. there's nothing else behind it that should show
    const t_vec4 tint = style::themes::active.popup.tint.get();
    t_vec4 out = lerp(style::themes::active.background.value, tint, tint.w);
    out.w = 1.f;
    return out;
}

static void begin(const char* name) { // a window that nothing shows of but what's put in it
    const style::scoped none(style::themes::active.background, t_color(0.f, 0.f, 0.f, 0.f));
    window::begin(name, t_vec2(0.f, 0.f), ui::size);
}

static void show_covered() { // the rest of the window isn't on the screen
    for (const t_rect& rect : covered) // a shader of the app's for popups may let through what's behind
        core::drawlist()->fill_rect(rect.min, rect.max, t_color(no_glass()), (float)style::general::rounding_popup);
    if (core::trial || covered == covered_before)
        return;
    covered_before = covered;
    std::vector<XRectangle> parts;
    for (const t_rect& rect : covered)
        for (const t_rect& row : celosia_glfw::x11::rows_of(core::in_window(rect), composited ? 0 : (int)style::general::rounding_popup)) // a compositor shows round corners the way they're drawn
            parts.push_back({ (short)row.min.x, (short)row.min.y, (unsigned short)row.width(), (unsigned short)row.height() });
    XShapeCombineRectangles(glfwGetX11Display(), (Window)platform::native_window(), ShapeBounding, 0, 0, parts.data(), (int)parts.size(), ShapeSet, Unsorted);
}

static void draw_entries(const std::vector<menu::t_entry>& entries, size_t& at, int level) {
    if (core::surface()->shown)
        covered.push_back(core::surface()->rect());
    while (at < entries.size() && entries[at].level >= level) {
        const menu::t_entry& entry = entries[at++];
        if (entry.level > level) // in a menu that's closed
            continue;
        core::push_id((int)entry.id);
        if (entry.line)
            menu::separator();
        else if (!entry.opens) {
            if (menu::item(entry.label.c_str(), entry.shortcut.empty() ? nullptr : entry.shortcut.c_str(), entry.checked, entry.enabled) && !core::trial)
                platform::tray_picked(entry.id);
        }
        else if (menu::sub(entry.label.c_str())) {
            draw_entries(entries, at, level + 1);
            menu::end();
        }
        core::pop_id();
    }
}

static void hold() { // what's clicked anywhere is for the menu, and so is every key. it isn't there right away
    Display* const display = glfwGetX11Display();
    const Window window = (Window)platform::native_window();
    if (holds || core::trial)
        return;
    holds = XGrabPointer(display, window, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask, GrabModeAsync, GrabModeAsync, None, None, CurrentTime) == GrabSuccess;
    if (holds)
        XGrabKeyboard(display, window, False, GrabModeAsync, GrabModeAsync, CurrentTime);
    else if (++tries > 100) // another program has it, and nothing would close the menu
        platform::close();
    else
        ui::animate();
}

static void draw_menu() {
    const std::shared_ptr<const platform::t_tray_look> look = platform::tray_look();
    const style::scoped tint(style::themes::active.popup.tint, style::t_tone(no_glass()));
    const style::scoped sharp(style::window::glass_blur, 0.f);
    ::begin("menu");
    covered.clear();
    const t_vec2 from = platform::window_rect().min, one = core::from_window(opened_at.min - from), other = core::from_window(opened_at.max - from);
    core::last.rect = t_rect(smaller(one, other), larger(one, other)); // it opens next to that
    if (!core::trial && std::exchange(opening, false)) {
        input::add_focus(true); // the window manager doesn't
        menu::open("menu");
    }
    const bool open = look && menu::begin("menu");
    if (open) {
        size_t next = 0;
        draw_entries(look->entries, next, 0);
        menu::end();
    }
    show_covered();
    window::end();
    if (open)
        hold();
    else if (!core::trial)
        platform::close();
}

static t_vec2 tip_padding() { return whole(style::frame::size_padding * 0.8f); }

static void draw_tip() {
    const std::shared_ptr<const platform::t_tray_look> look = platform::tray_look();
    const style::t_look::t_tooltip& how = style::themes::active.tooltip;
    const style::scoped tint(style::themes::active.popup.tint, style::t_tone(no_glass()));
    const style::scoped sharp(style::window::glass_blur, 0.f);
    ::begin("tip");
    covered.assign(1, t_rect(t_vec2(0.f, 0.f), ui::size));
    popup::begin_floating(core::id("tip"), t_vec2(0.f, 0.f), ui::size, tip_padding(), false);
    if (look)
        core::drawlist()->text(tip_padding(), how.text, look->tip.c_str(), nullptr, { .wrap_width = how.width * style::scale });
    core::end_surface();
    show_covered();
    window::end();
}

void celosia_glfw::tray::open_menu(const t_rect& icon) {
    const std::shared_ptr<const platform::t_tray_look> look = platform::tray_look();
    if (!look || look->entries.empty() || windows::is_open(menu_window))
        return;
    x11::special = prepare;
    opened_at = icon;
    opening = true;
    const t_rect screen = platform::screen_at(icon.center()).all;
    windows::open(menu_window, screen.size() / style::scale, draw_menu, { .pos = screen.min, .apart = true });
}

void celosia_glfw::tray::open_tip(const t_rect& icon) {
    const std::shared_ptr<const platform::t_tray_look> look = platform::tray_look();
    if (!look || look->tip.empty() || windows::is_open(tip_window) || windows::is_open(menu_window))
        return;
    x11::special = prepare;
    const t_vec2 text = core::font()->measure(look->tip.c_str(), nullptr, 0.f, style::themes::active.tooltip.width * style::scale);
    const t_vec2 size = whole(text + tip_padding() * 2.f + t_vec2(0.99f, 0.99f));
    const t_rect screen = platform::screen_at(icon.center()).all;
    const float gap = 6.f * style::scale;
    const t_vec2 pos(clamp(icon.center().x - size.x * 0.5f, screen.min.x, larger(screen.min.x, screen.max.x - size.x)), icon.max.y + gap + size.y <= screen.max.y ? icon.max.y + gap : icon.min.y - gap - size.y);
    windows::open(tip_window, (size + t_vec2(0.1f, 0.1f)) / style::scale, draw_tip, { .pos = whole(pos), .apart = true });
}

void celosia_glfw::tray::close_tip() { windows::close(tip_window); }

static const ui::t_kept shared(ui::of_app, opened_at, opening, composited);
static const ui::t_kept kept(holds, tries, covered, covered_before);
#endif
