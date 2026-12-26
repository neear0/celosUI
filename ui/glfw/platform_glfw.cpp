#include "atspi.h"
#include "desktop.h"
#include "selection_x11.h"
#include "../system/given.h"
#include <atomic>
#include <optional>
#include <utility>

// celosia::platform on top of glfw windows and the vulkan renderer in this folder

// the window being worked with, each has its own of these (listed at the end)
static GLFWwindow* glfw_window = nullptr;
// its state as its events tell it, asking for it waits for the x server
static bool iconified = false, maximized = false, full = false;
static t_rect normal_rect;   // the window's when it was neither maximized nor full screen, restore() puts it back
static t_vec2 window_pos, window_size, framebuffer_size;
static t_vec2 last_scale(1.f, 1.f); // framebuffer_scale()
static float content_scale = 1.f; // of the monitor it's on
static float shows_for = 1.f / 60.f; // a frame, on the monitor the window opened on
static bool visible = false; // it's shown along with its first frame, so it's never seen empty
static bool to_front = false; // with that one it also comes to the front, see set_shown()
struct t_blurred { // the desktop behind it, as the compositor was told last
    bool on = false;
    float rounding = 0.f;
    t_vec2 size;
};
static t_blurred blurred;
static bool special = false; // not one of the app's own, see x11::special
static t_vec2 smallest; // what the window manager was told last, see follow_min_size()
static t_rect told;     // where the window was put last, from here

static std::vector<GLFWwindow*> opened; // all of them
static std::vector<celosia::platform::t_icon> icons; // platform::icon, large ones first
static std::atomic<bool> waits_for_events = false; // wake() comes from other threads
static bool blur = false; // set_blur()
static bool can_blur = false; // the compositor can blur the desktop behind a window
static std::array<GLFWcursor*, celosia::ui::cursor_count> cursors{}; // the ones that were used

static void input_callbacks(GLFWwindow* window); // the window's events into celosia::input, see below

static void error_callback(int error, const char* description) {
    std::cerr << "[glfw] error " << error << ": " << description << std::endl;
}

static GLFWmonitor* monitor_at(t_vec2 pos) { // the monitor the window opens on, the primary one when pos is on none
    int count = 0;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; i++) {
        int x, y;
        glfwGetMonitorPos(monitors[i], &x, &y);
        const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]);
        if (mode && pos.x >= x && pos.y >= y && pos.x < x + mode->width && pos.y < y + mode->height)
            return monitors[i];
    }
    return glfwGetPrimaryMonitor();
}

static bool create_renderer() { return celosia_glfw::renderer::create() && celosia_glfw::effect_renderer::create(); } // for all windows

static void follow_min_size() { // for the window manager's own ways to resize it, it goes along with the scale
    using namespace celosia;
    const t_vec2 now(rounded(platform::min_size.x * style::scale), rounded(platform::min_size.y * style::scale));
    if (!platform::resizable || now.x == smallest.x && now.y == smallest.y)
        return;
    smallest = now;
    glfwSetWindowSizeLimits(glfw_window, (int)now.x, (int)now.y, GLFW_DONT_CARE, GLFW_DONT_CARE);
}

static bool create_window(const char* title, t_vec2 pos, t_vec2 size, float zoom, celosia::ui::t_state* state) { // hidden, size is at scale 1
    using namespace celosia;
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);     // the ui draws its own titlebar
    glfwWindowHint(GLFW_FLOATING, platform::topmost ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, platform::resizable ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);  // a full screen window stays when another one gets the focus
    glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);       // shown once it's in place
    const std::string& app = platform::app_id.empty() ? platform::opened_as : platform::app_id; // desktops find its .desktop file by that, and put its windows together
    glfwWindowHintString(GLFW_X11_CLASS_NAME, app.c_str());
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, app.c_str());
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, app.c_str());

    // set_scale() takes ui::size along with the other sizes, the window follows it. x11 has one scale for every monitor (Xft.dpi)
    content_scale = 1.f;
    if (GLFWmonitor* monitor = monitor_at(pos)) {
        float scale_y;
        glfwGetMonitorContentScale(monitor, &content_scale, &scale_y);
        if (const GLFWvidmode* mode = glfwGetVideoMode(monitor); mode && mode->refreshRate > 0)
            shows_for = 1.f / (float)mode->refreshRate;
    }
    ui::size = size * style::scale;
    style::set_scale(content_scale * zoom);
    glfw_window = glfwCreateWindow((int)ui::size.x, (int)ui::size.y, title, nullptr, nullptr);
    if (!glfw_window)
        return false;
    opened.push_back(glfw_window);
    glfwSetWindowUserPointer(glfw_window, state);
    glfwSetWindowPos(glfw_window, (int)pos.x, (int)pos.y);
    follow_min_size();
    return true;
}

static void follow_blur() { // the desktop behind the window is blurred as far as its corners go
    const t_blurred now = { blur && can_blur && !special && celosia::style::themes::active.effects.glass > 0.f, celosia::style::window::rounding(), window_size };
    if (now.on == blurred.on && (!now.on || now.rounding == blurred.rounding && now.size.x == blurred.size.x && now.size.y == blurred.size.y))
        return;
    blurred = now;
    celosia_glfw::x11::set_blur(glfw_window, now.on, now.rounding);
}

static void wear_icon() {
    if (icons.empty()) // each out of the one before, that's less to add up
        for (int size = 256; size >= 16; size = size > 64 || size == 32 ? size / 2 : size - 16) // 256 128 64 48 32 16
            icons.push_back((icons.empty() ? celosia::platform::icon : icons.back()).sized(size));
    std::vector<GLFWimage> images;
    for (celosia::platform::t_icon& icon : icons)
        if (icon.width > 0)
            images.push_back({ icon.width, icon.height, icon.rgba.data() });
    glfwSetWindowIcon(glfw_window, (int)images.size(), images.data());
}

void celosia::platform::set_icon(const t_icon& to) {
    icon = to;
    icons.clear();
    if (on_screen())
        windows::each([] { wear_icon(); });
}

static void finish_window() {
    if (!celosia::platform::icon.rgba.empty())
        wear_icon();
    special = celosia_glfw::x11::special && celosia_glfw::x11::special(glfw_window);
    input_callbacks(glfw_window);
    celosia_glfw::x11::offer_to_wait(glfw_window);
    celosia_glfw::x11::refuse_drops(glfw_window);
    normal_rect = celosia::platform::window_rect();
    follow_blur();
}

static void show_window() {
    if (!glfw_window || std::exchange(visible, true))
        return;
    vkQueueWaitIdle(celosia_glfw::vulkan::queue); // or it's empty for as long as the first frame takes
    glfwShowWindow(glfw_window);
    if (std::exchange(to_front, false))
        celosia_glfw::x11::activate(glfw_window);
}

void celosia::platform::set_shown(bool shown) {
    if (!glfw_window)
        return;
    if (!shown && std::exchange(visible, false))
        glfwHideWindow(glfw_window);
    to_front = shown;
}

bool celosia::platform::create(const char* title, t_vec2 pos, t_vec2 size) {
    windows::start();
    opened_as = title;
    if (volkInitialize() != VK_SUCCESS) {
        std::cerr << "[vulkan] no vulkan loader found, install your gpu's vulkan driver" << std::endl;
        return false;
    }

    glfwSetErrorCallback(error_callback);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (glfwPlatformSupported(GLFW_PLATFORM_X11)) // wayland doesn't let windows move themselves or stay on top, xwayland does
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
    celosia_glfw::x11::follow_input_method();
    if (!glfwInit())
        return false;
    waits_for_events = true;
    celosia_glfw::desktop::ask();

    if (!create_window(title, pos, size, 1.f, nullptr) || !celosia_glfw::vulkan::create_device(glfw_window) ||
        !celosia_glfw::vulkan::create_frames(glfw_window, {}) || !create_renderer()) {
        destroy(); // undoes whatever got made so far
        return false;
    }
    celosia_glfw::effect_renderer::create_backdrop();

    can_blur = celosia_glfw::x11::blur_supported(glfw_window);
    if (!can_blur) // nothing blurs the desktop, use the shader background
        style::window::background = style::window::shader;
    set_blur(style::window::background == style::window::blur);
    finish_window();
    return true;
}

bool celosia::platform::create_offscreen(t_vec2 size) {
    if (volkInitialize() != VK_SUCCESS) {
        std::cerr << "[vulkan] no vulkan loader found, install your gpu's vulkan driver" << std::endl;
        return false;
    }
    window_size = framebuffer_size = ui::size = size;
    style::window::background = style::window::shader;
    if (!celosia_glfw::vulkan::create_device(nullptr) || !celosia_glfw::vulkan::create_frames(nullptr, size) || !create_renderer()) {
        destroy();
        return false;
    }
    celosia_glfw::effect_renderer::create_backdrop();
    return true;
}

bool celosia::platform::resize_offscreen(t_vec2 size) {
    if (glfw_window || size.x < 1.f || size.y < 1.f)
        return false;
    if (size.x == window_size.x && size.y == window_size.y)
        return true;
    celosia_glfw::vulkan::destroy_frames();
    window_size = framebuffer_size = size;
    if (!celosia_glfw::vulkan::create_frames(nullptr, size))
        return false;
    celosia_glfw::effect_renderer::create_backdrop();
    ui::redraw();
    return true;
}

bool celosia::platform::open_window(const char* title, t_vec2 pos, t_vec2 size, float zoom, bool apart, ui::t_state* state) {
    if (device_lost) // the first one's next frame makes it again, this one is tried again after it
        return false;
    GLFWwindow* const first = [] { const ui::meanwhile in(nullptr); return glfw_window; }();
    if (!first) {
        window_size = framebuffer_size = ui::size = t_vec2(rounded(size.x * style::scale), rounded(size.y * style::scale));
        if (!celosia_glfw::vulkan::create_frames(nullptr, ui::size))
            return false;
        celosia_glfw::effect_renderer::create_backdrop();
        return true;
    }
    if (!create_window(title, pos, size, zoom, state) || !celosia_glfw::vulkan::create_frames(glfw_window, {})) {
        close_window();
        return false;
    }
    celosia_glfw::effect_renderer::create_backdrop();
    if (!apart)
        celosia_glfw::x11::keep_above(glfw_window, first);
    finish_window();
    return true;
}

void celosia::platform::close_window() {
    celosia_glfw::vulkan::destroy_frames();
    if (!glfw_window)
        return;
    show_preview({}); // it may be held somewhere
    celosia_glfw::x11::stop_waiting();
    celosia_glfw::x11::forget_input_method(glfw_window);
    celosia_glfw::atspi::close_window(glfw_window);
    std::erase(opened, glfw_window);
    glfwDestroyWindow(glfw_window);
    glfw_window = nullptr;
    iconified = maximized = full = visible = to_front = false;
    blurred = {};
    smallest = {};
}

void celosia::platform::set_title(const char* title) {
    if (glfw_window)
        glfwSetWindowTitle(glfw_window, title);
}

bool celosia::platform::on_screen() { return !opened.empty(); }
float celosia::platform::frame_time() { return shows_for; }
float celosia::platform::zoom() { return style::scale / content_scale; }
bool celosia::platform::ready(float seconds) { return celosia_glfw::vulkan::ready(seconds); }

void celosia::platform::handle_events(float seconds) {
    celosia_glfw::vulkan::send_uploads(); // the last frame took them along, unless it was the same as the one before
    if (celosia_glfw::x11::waited_for > 0)
        windows::each([] {
            if (!celosia_glfw::x11::drawn())
                return;
            while (!celosia_glfw::vulkan::ready(0.02f)); // it gives up after a while
            if (!celosia_glfw::vulkan::swapchain_rebuild) // or the next frame is the one that has the window's size
                celosia_glfw::x11::answer();
        });
    if (seconds > 0.05f) { // nothing moves, so there may be no next frame that what's left would be freed after
        celosia_glfw::vulkan::finish();
        celosia_glfw::textures::release_spare(0);
        celosia_glfw::x11::open_input_method();
    }
    if (seconds > 0.f)
        glfwWaitEventsTimeout(celosia_glfw::x11::asks_about_keys() ? smaller(seconds, 0.1f) : seconds);
    else
        glfwPollEvents();
    celosia_glfw::x11::settle_keys(3); // most answer within one or two, what was typed shows in the next frame already
    if (visible)
        celosia_glfw::atspi::follow((int)opened.size());
}

void celosia::platform::wake() {
    if (waits_for_events)
        glfwPostEmptyEvent();
}

void celosia::platform::new_frame() {
    if (!glfw_window)
        return;
    celosia_glfw::x11::draws();
    if (window_state() == window_normal && !iconified)
        normal_rect = window_rect();
    if (celosia_glfw::vulkan::swapchain_rebuild && !device_lost) {
        celosia_glfw::vulkan::resize_swapchain(glfw_window);
        ui::redraw(); // the frame it was noticed in may not have been shown
    }
    follow_blur();
}

t_vec2 celosia::platform::display_size() {
    return iconified || hidden() ? t_vec2(0, 0) : window_size;
}

t_vec2 celosia::platform::framebuffer_scale() { // the last one known while the window is minimized
    if (window_size.x > 0.f && window_size.y > 0.f && framebuffer_size.x > 0.f && framebuffer_size.y > 0.f)
        last_scale = framebuffer_size / window_size;
    return last_scale;
}

void celosia::platform::present() {
    if (device_lost)
        return;
    resources::fonts::upload();
    t_draw_data* draw_data = core::draw_data();
    finish_textures(draw_data);
    if (draw_data->size.x <= 0.0f || draw_data->size.y <= 0.0f) // minimized
        return;
    celosia_glfw::vulkan::render(draw_data);
    show_window(); // before it's presented, x11 drops what a hidden window is given
    celosia_glfw::vulkan::present();
}

static void destroy_device() { // with everything on it
    using namespace celosia_glfw;
    celosia::windows::each([] { vulkan::destroy_frames(); });
    vulkan::destroy_queue();
    textures::destroy();
    effect_renderer::destroy();
    renderer::destroy();
    vulkan::destroy_device();
}

bool celosia::platform::renew_device() {
    destroy_device();
    bool made = celosia_glfw::vulkan::create_device(glfw_window);
    windows::each([&made] { made = made && celosia_glfw::vulkan::create_frames(glfw_window, window_size); });
    if (!made || !create_renderer())
        return false;
    windows::each([] {
        celosia_glfw::effect_renderer::create_backdrop();
        ui::redraw();
        windows::happened();
    });
    return true;
}

void celosia::platform::destroy() { // also cleans up after a create() that failed partway
    end_parts();
    windows::destroy();
    if (celosia_glfw::vulkan::device)
        vkDeviceWaitIdle(celosia_glfw::vulkan::device);
    resources::images::clear();
    resources::fonts::release();
    destroy_textures();
    destroy_device();
    device_lost = false;
    close_window();
    celosia_glfw::x11::forget_input_method(nullptr);
    celosia_glfw::atspi::close();
    celosia_glfw::desktop::close();
    waits_for_events = false;
    glfwTerminate();
    cursors = {}; // it freed them
}

static int glfw_key(int key) { // celosia::keys (windows virtual key codes) to glfw, -1 when there's no match
    if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z'))
        return key; // glfw uses ascii for these as well
    if (key >= celosia::keys::f1 && key < celosia::keys::f1 + 12)
        return GLFW_KEY_F1 + (key - celosia::keys::f1);

    switch (key) {
    case celosia::keys::backspace: return GLFW_KEY_BACKSPACE;
    case celosia::keys::tab: return GLFW_KEY_TAB;
    case celosia::keys::enter: return GLFW_KEY_ENTER;
    case celosia::keys::escape: return GLFW_KEY_ESCAPE;
    case celosia::keys::space: return GLFW_KEY_SPACE;
    case celosia::keys::left: return GLFW_KEY_LEFT;
    case celosia::keys::up: return GLFW_KEY_UP;
    case celosia::keys::right: return GLFW_KEY_RIGHT;
    case celosia::keys::down: return GLFW_KEY_DOWN;
    case celosia::keys::insert: return GLFW_KEY_INSERT;
    case celosia::keys::del: return GLFW_KEY_DELETE;
    case celosia::keys::home: return GLFW_KEY_HOME;
    case celosia::keys::end: return GLFW_KEY_END;
    case celosia::keys::page_up: return GLFW_KEY_PAGE_UP;
    case celosia::keys::page_down: return GLFW_KEY_PAGE_DOWN;
    case celosia::keys::menu: return GLFW_KEY_MENU;
    }
    return -1;
}

static int celosia_key(int glfw) { // glfw to celosia::keys, -1 when there's no match
    switch (glfw) {
    case GLFW_KEY_LEFT_SHIFT: case GLFW_KEY_RIGHT_SHIFT: return celosia::keys::shift;
    case GLFW_KEY_LEFT_CONTROL: case GLFW_KEY_RIGHT_CONTROL: return celosia::keys::control;
    case GLFW_KEY_LEFT_ALT: case GLFW_KEY_RIGHT_ALT: return celosia::keys::alt;
    case GLFW_KEY_KP_ENTER: return celosia::keys::enter;
    }
    for (int key = 0; key < 256 && glfw != GLFW_KEY_UNKNOWN; key++)
        if (glfw_key(key) == glfw)
            return key;
    return -1;
}

struct t_event { // came in for this window, which is the one that's worked with then
    const celosia::ui::meanwhile in;
    explicit t_event(GLFWwindow* window) : in((celosia::ui::t_state*)glfwGetWindowUserPointer(window)) { celosia::windows::happened(); }
};

static void input_callbacks(GLFWwindow* window) {
    glfwSetCursorPosCallback(window, [](GLFWwindow* w, double x, double y) {
        const t_event event(w);
        celosia::input::add_mouse_pos(t_vec2((float)x, (float)y));
        celosia_glfw::x11::mouse_moved();
    });
    glfwSetCursorEnterCallback(window, [](GLFWwindow* w, int entered) {
        const t_event event(w);
        if (entered) { // where it came in, the position callback only follows once it moves
            double x, y;
            glfwGetCursorPos(w, &x, &y);
            celosia::input::add_mouse_pos(t_vec2((float)x, (float)y));
        }
        else {
            celosia::input::add_mouse_pos(t_vec2(-FLT_MAX, -FLT_MAX));
            celosia_glfw::x11::took(w);
        }
    });
    glfwSetMouseButtonCallback(window, [](GLFWwindow* w, int button, int action, int) {
        const t_event event(w);
        if (button == GLFW_MOUSE_BUTTON_LEFT)
            celosia_glfw::x11::mouse_button(w, action == GLFW_PRESS);
        const int ours = button == GLFW_MOUSE_BUTTON_LEFT ? celosia::input::left : button == GLFW_MOUSE_BUTTON_RIGHT ? celosia::input::right : button == GLFW_MOUSE_BUTTON_MIDDLE ? celosia::input::middle : -1;
        if (ours != -1)
            celosia::input::add_mouse_button(ours, action == GLFW_PRESS);
    });
    glfwSetScrollCallback(window, [](GLFWwindow* w, double, double y) {
        const t_event event(w);
        celosia::input::add_wheel((float)y);
    });
    glfwSetKeyCallback(window, [](GLFWwindow* w, int key, int scancode, int action, int) {
        const t_event event(w);
        int ours = celosia_key(key);
        if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z || key == GLFW_KEY_SEMICOLON || key == GLFW_KEY_COMMA) // glfw names keys by where they are on an us keyboard, ctrl+a is the key that types an a
            if (const char* name = glfwGetKeyName(key, scancode); name && name[0] >= 'a' && name[0] <= 'z' && !name[1])
                ours = name[0] - 'a' + 'A';
        if (ours != -1)
            celosia::input::add_key(ours, action != GLFW_RELEASE);
    });
    glfwSetCharCallback(window, [](GLFWwindow* w, unsigned int character) {
        const t_event event(w);
        celosia::input::add_char(character);
    });
    int x, y, w, h;
    glfwGetWindowPos(window, &x, &y);
    window_pos = t_vec2((float)x, (float)y);
    glfwGetWindowSize(window, &w, &h);
    window_size = t_vec2((float)w, (float)h);
    glfwGetFramebufferSize(window, &w, &h);
    framebuffer_size = t_vec2((float)w, (float)h);
    glfwSetWindowPosCallback(window, [](GLFWwindow* w, int x, int y) {
        const t_event event(w);
        window_pos = t_vec2((float)x, (float)y);
        if (window_pos.x != told.min.x || window_pos.y != told.min.y)
            celosia_glfw::x11::took(w);
    });
    glfwSetWindowSizeCallback(window, [](GLFWwindow* window, int w, int h) {
        const t_event event(window);
        window_size = t_vec2((float)w, (float)h);
        if (window_size.x != told.width() || window_size.y != told.height())
            celosia_glfw::x11::took(window);
    });
    glfwSetFramebufferSizeCallback(window, [](GLFWwindow* window, int w, int h) {
        const t_event event(window);
        framebuffer_size = t_vec2((float)w, (float)h);
        celosia_glfw::vulkan::swapchain_rebuild = true;
        celosia::ui::redraw(); // right away, until then the window has the last size's frame in it
    });
    glfwSetWindowRefreshCallback(window, [](GLFWwindow* w) { // what was on screen is gone
        const t_event event(w);
        celosia::ui::redraw();
    });
    glfwSetWindowIconifyCallback(window, [](GLFWwindow* w, int now) {
        const t_event event(w);
        iconified = now != 0;
    });
    glfwSetWindowMaximizeCallback(window, [](GLFWwindow* w, int now) {
        const t_event event(w);
        maximized = now != 0;
    });
    glfwSetWindowCloseCallback(window, [](GLFWwindow* w) {
        const t_event event(w);
        glfwSetWindowShouldClose(w, GLFW_FALSE);
        celosia::platform::ask_to_close();
    });
    glfwSetWindowContentScaleCallback(window, [](GLFWwindow* w, float now, float) { // it's on another monitor. never on x11, which has one scale
        const t_event event(w);
        celosia::style::set_scale(celosia::style::scale * now / content_scale); // ui::size too, the window follows
        content_scale = now;
    });
    glfwSetWindowFocusCallback(window, [](GLFWwindow* w, int focused) {
        const t_event event(w);
        celosia_glfw::x11::focus_changed(w, focused != 0);
        celosia::input::add_focus(focused != 0);
        if (focused && glfwGetWindowAttrib(w, GLFW_HOVERED)) { // losing it forgot where the mouse is, a click may come before it moves
            double x, y;
            glfwGetCursorPos(w, &x, &y);
            celosia::input::add_mouse_pos(t_vec2((float)x, (float)y));
        }
    });
}

template<class F> static bool in_any(const F& f) { // of the app's windows
    for (GLFWwindow* window : opened)
        if (f(window))
            return true;
    return false;
}
static bool button_held(int button) { return in_any([button](GLFWwindow* window) { return glfwGetMouseButton(window, button) == GLFW_PRESS; }); }
static bool one_held(int left, int right) { return in_any([=](GLFWwindow* window) { return glfwGetKey(window, left) == GLFW_PRESS || glfwGetKey(window, right) == GLFW_PRESS; }); }

bool celosia::platform::key_held(int key) { // glfw only sees input aimed at its own windows. there's none yet when initialize::context() watches the mouse
    switch (key) {
    case keys::mouse_left: return button_held(GLFW_MOUSE_BUTTON_LEFT);
    case keys::mouse_right: return button_held(GLFW_MOUSE_BUTTON_RIGHT);
    case keys::mouse_middle: return button_held(GLFW_MOUSE_BUTTON_MIDDLE);
    case keys::shift: return one_held(GLFW_KEY_LEFT_SHIFT, GLFW_KEY_RIGHT_SHIFT);
    case keys::control: return one_held(GLFW_KEY_LEFT_CONTROL, GLFW_KEY_RIGHT_CONTROL);
    case keys::alt: return one_held(GLFW_KEY_LEFT_ALT, GLFW_KEY_RIGHT_ALT);
    }
    const int glfw = glfw_key(key);
    return glfw != -1 && one_held(glfw, glfw);
}

t_vec2 celosia::platform::cursor_pos() { // asks the x server, glfw reports the cursor relative to the window and the window may just have moved
    if (!glfw_window)
        return t_vec2(-FLT_MAX, -FLT_MAX);
    double x, y;
    int window_x, window_y;
    glfwGetCursorPos(glfw_window, &x, &y);
    glfwGetWindowPos(glfw_window, &window_x, &window_y);
    return t_vec2((float)(window_x + x), (float)(window_y + y));
}

t_rect celosia::platform::window_rect() {
    return t_rect(window_pos, window_pos + window_size);
}

t_vec2 celosia::platform::screen_size() {
    const GLFWvidmode* mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
    return mode ? t_vec2((float)mode->width, (float)mode->height) : t_vec2(0, 0);
}

celosia::platform::t_screen celosia::platform::screen_at(t_vec2 pos) {
    t_screen screen;
    GLFWmonitor* monitor = monitor_at(pos);
    const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
    if (!mode)
        return screen;
    int x, y, width, height;
    glfwGetMonitorPos(monitor, &x, &y);
    screen.all = t_rect((float)x, (float)y, (float)(x + mode->width), (float)(y + mode->height));
    glfwGetMonitorWorkarea(monitor, &x, &y, &width, &height);
    screen.work = t_rect((float)x, (float)y, (float)(x + width), (float)(y + height));
    return screen;
}

t_vec2 celosia::platform::size_before_snap() { return t_vec2(0.f, 0.f); } // the window manager gives it back itself

void celosia::platform::move(t_vec2 pos) {
    told = t_rect(pos, pos + window_size);
    if (glfw_window)
        glfwSetWindowPos(glfw_window, (int)pos.x, (int)pos.y);
}

void celosia::platform::resize(t_vec2 size) {
    if (!glfw_window)
        return;
    follow_min_size(); // first, or it may not get as small as it should
    if (window_state() == window_normal && (size.x != window_size.x || size.y != window_size.y))
        glfwSetWindowSize(glfw_window, (int)size.x, (int)size.y);
}

void celosia::platform::set_window_rect(t_rect rect) {
    told = rect;
    if (!glfw_window || celosia_glfw::x11::place(glfw_window, rect))
        return;
    glfwSetWindowPos(glfw_window, (int)rect.min.x, (int)rect.min.y);
    glfwSetWindowSize(glfw_window, (int)rect.width(), (int)rect.height());
}

bool celosia::platform::drag(int edges, t_vec2 from) { return glfw_window && celosia_glfw::x11::drag(glfw_window, edges, from); }

celosia::platform::e_window_state celosia::platform::window_state() {
    return full ? window_fullscreen : maximized ? window_maximized : window_normal;
}

void celosia::platform::maximize() { // the window manager does it, and only to a window that can be resized
    if (glfw_window && window_state() == window_normal)
        glfwMaximizeWindow(glfw_window);
}

void celosia::platform::fullscreen() {
    if (!glfw_window || full)
        return;
    GLFWmonitor* monitor = monitor_at(window_rect().center());
    const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
    if (!mode)
        return;
    full = true;
    glfwSetWindowMonitor(glfw_window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
}

static bool bring_back() { // when it's minimized
    if (!glfwGetWindowAttrib(glfw_window, GLFW_ICONIFIED))
        return false;
    if (!celosia_glfw::x11::map(glfw_window)) // glfw waits until the window shows, and never stops when gnome says something else first
        glfwRestoreWindow(glfw_window);
    celosia_glfw::x11::activate(glfw_window);
    glfwFocusWindow(glfw_window); // gnome only brings it back for this
    return true;
}

void celosia::platform::restore() {
    if (!glfw_window || bring_back())
        return;
    if (full) {
        full = false;
        glfwSetWindowMonitor(glfw_window, nullptr, (int)normal_rect.min.x, (int)normal_rect.min.y, (int)normal_rect.width(), (int)normal_rect.height(), GLFW_DONT_CARE);
    }
    else
        glfwRestoreWindow(glfw_window);
}

void celosia::platform::minimize() {
    std::optional<ui::meanwhile> in;
    if (windows::stays_above()) // the one it stays above takes it along
        in.emplace(nullptr);
    if (!glfw_window || hidden())
        return;
    show_window(); // one that isn't there yet can't be
    glfwIconifyWindow(glfw_window);
}

void celosia::platform::focus() {
    if (hidden())
        return show();
    if (!glfw_window || bring_back())
        return;
    celosia_glfw::x11::activate(glfw_window);
    glfwFocusWindow(glfw_window);
}

void celosia::platform::attention() {
    if (glfw_window)
        glfwRequestWindowAttention(glfw_window);
}

void celosia::platform::show_preview(const t_preview& preview) {
    if (glfw_window)
        celosia_glfw::x11::show_preview(preview, window_rect());
}

void* celosia::platform::native_window() {
    return glfw_window ? celosia_glfw::x11::handle(glfw_window) : nullptr;
}

void celosia::platform::bring_to_top() {
    // GLFW_FLOATING already keeps the window above others, raising it would steal the focus
}

GLFWwindow* celosia_glfw::current_window() { return glfw_window; }

static std::string offscreen_clipboard; // tests don't touch the user's

std::string celosia::platform::clipboard() {
    if (!glfw_window)
        return offscreen_clipboard;
    if (std::string text; celosia_glfw::x11::copied_text(text))
        return text;
    const char* text = glfwGetClipboardString(glfw_window); // null when there's no text in it
    return text ? text : "";
}

void celosia::platform::set_clipboard(const std::string& text) {
    if (glfw_window) {
        glfwSetClipboardString(glfw_window, text.c_str());
        celosia_glfw::x11::copies();
    }
    else {
        offscreen_clipboard = text;
        given::offscreen = { .text = true };
    }
}

void celosia::platform::set_cursor(ui::e_cursor cursor) {
    const int shapes[] = { 0, GLFW_IBEAM_CURSOR, GLFW_RESIZE_EW_CURSOR, GLFW_RESIZE_NS_CURSOR, GLFW_RESIZE_NWSE_CURSOR, GLFW_RESIZE_NESW_CURSOR, GLFW_POINTING_HAND_CURSOR };
    static_assert(std::size(shapes) == ui::cursor_count);
    if (!glfw_window)
        return;
    GLFWcursor*& made = cursors[cursor];
    if (!made && shapes[cursor]) {
        glfwSetErrorCallback(nullptr); // not every cursor theme has the diagonal ones, the horizontal one does for them
        made = glfwCreateStandardCursor(shapes[cursor]);
        if (!made)
            made = glfwCreateStandardCursor(GLFW_RESIZE_EW_CURSOR);
        glfwSetErrorCallback(error_callback);
    }
    glfwSetCursor(glfw_window, made);
}

void celosia::platform::set_text_input(const t_rect* cursor) {
    if (!glfw_window)
        return;
    celosia_glfw::x11::set_text_input(glfw_window, cursor);
    celosia_glfw::atspi::typed_at(glfw_window, cursor);
}
void celosia::platform::end_composition() { celosia_glfw::x11::end_composition(); }

const celosia::platform::t_preferences& celosia::platform::preferences() { return celosia_glfw::desktop::preferences(); }
void celosia::platform::describe(const accessibility::t_tree&, const accessibility::t_tree&) {
    if (glfw_window)
        celosia_glfw::atspi::describe(glfw_window);
}
void celosia::platform::announce(const char* text, bool now) { celosia_glfw::atspi::announce(glfw_window, text, now); }

bool celosia::platform::blur_supported() { return can_blur; } // only known after create(), the compositor is asked once
void celosia::platform::set_blur(bool enabled) { blur = enabled; } // each window follows with its next frame

static const celosia::ui::t_kept kept(celosia::ui::of_window, glfw_window, iconified, maximized, full, normal_rect, window_pos, window_size, framebuffer_size, last_scale, content_scale, shows_for, visible, to_front, blurred, special, smallest, told);
