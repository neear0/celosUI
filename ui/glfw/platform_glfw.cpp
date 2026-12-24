#include "../glfw/ui_glfw.h"

// celosia::platform on top of a glfw window and the vulkan renderer in this folder

static GLFWwindow* glfw_window = nullptr;
// the window's state as its events tell it, asking for it waits for the x server
static bool iconified = false, maximized = false, full = false;
static ImRect normal_rect;   // the window's when it was neither maximized nor full screen, restore() puts it back
static ImVec2 window_pos, window_size, framebuffer_size;
static float content_scale = 1.f; // of the monitor it's on
static float frame_time = 1.f / 60.f; // of the monitor the window opened on
static bool blurred = false; // set_blur()
static bool blur = false; // the compositor can blur the desktop behind the window
static bool backends = false; // ImGui's vulkan backend is initialized

static void input_callbacks(GLFWwindow* window); // the window's events into celosia::input, see below

static void error_callback(int error, const char* description) {
    std::cerr << "[glfw] error " << error << ": " << description << std::endl;
}

static GLFWmonitor* monitor_at(ImVec2 pos) { // the monitor the window opens on, the primary one when pos is on none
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

static bool create_renderer() { // ImGui's and the effects', on the device and its frames
    ImGui_ImplVulkan_InitInfo init_info = {};
    init_info.Instance = celosia_glfw::vulkan::instance;
    init_info.PhysicalDevice = celosia_glfw::vulkan::physical_device;
    init_info.Device = celosia_glfw::vulkan::device;
    init_info.QueueFamily = celosia_glfw::vulkan::queue_family;
    init_info.Queue = celosia_glfw::vulkan::queue;
    init_info.DescriptorPool = celosia_glfw::vulkan::descriptor_pool;
    init_info.MinImageCount = celosia_glfw::vulkan::min_image_count;
    init_info.ImageCount = celosia_glfw::vulkan::window_data.ImageCount;
    init_info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    init_info.CheckVkResultFn = celosia_glfw::vulkan::check_result;
    ImGui_ImplVulkan_Init(&init_info, celosia_glfw::vulkan::window_data.RenderPass);
    backends = true;
    return celosia_glfw::effect_renderer::create();
}

bool celosia::platform::create(const char* title, ImVec2 pos, ImVec2 size) {
    if (volkInitialize() != VK_SUCCESS) {
        std::cerr << "[vulkan] no vulkan loader found, install your gpu's vulkan driver" << std::endl;
        return false;
    }

    glfwSetErrorCallback(error_callback);
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    if (glfwPlatformSupported(GLFW_PLATFORM_X11)) // wayland doesn't let windows move themselves or stay on top, xwayland does
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
    if (!glfwInit())
        return false;

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);     // the ui draws its own titlebar
    glfwWindowHint(GLFW_FLOATING, topmost ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, resizable ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);  // a full screen window stays when another one gets the focus
    glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);       // shown once it's in place

    // set_scale() takes ui::size along with the other sizes, the window follows it. x11 has one scale for every monitor (Xft.dpi)
    float scale = 1.f, scale_y = 1.f;
    if (GLFWmonitor* monitor = monitor_at(pos)) {
        glfwGetMonitorContentScale(monitor, &scale, &scale_y);
        if (const GLFWvidmode* mode = glfwGetVideoMode(monitor); mode && mode->refreshRate > 0)
            frame_time = 1.f / (float)mode->refreshRate;
    }
    ui::size = size * style::scale;
    style::set_scale(scale);
    content_scale = scale;
    glfw_window = glfwCreateWindow((int)ui::size.x, (int)ui::size.y, title, nullptr, nullptr);
    if (!glfw_window) {
        destroy(); // undoes whatever got made so far
        return false;
    }
    glfwSetWindowPos(glfw_window, (int)pos.x, (int)pos.y);
    if (resizable) // for the window manager's own ways to resize it
        glfwSetWindowSizeLimits(glfw_window, (int)IM_ROUND(min_size.x * style::scale), (int)IM_ROUND(min_size.y * style::scale), GLFW_DONT_CARE, GLFW_DONT_CARE);

    if (!celosia_glfw::vulkan::create_device(glfw_window)) {
        destroy();
        return false;
    }

    input_callbacks(glfw_window);
    normal_rect = window_rect();

    if (!create_renderer()) {
        destroy();
        return false;
    }

    blur = celosia_glfw::x11::blur_supported(glfw_window);
    if (blur)
        set_blur(style::window::background == style::window::blur);
    else // nothing blurs the desktop, use the shader background
        style::window::background = style::window::shader;

    glfwShowWindow(glfw_window);
    return true;
}

bool celosia::platform::create_offscreen(ImVec2 size) {
    if (volkInitialize() != VK_SUCCESS) {
        std::cerr << "[vulkan] no vulkan loader found, install your gpu's vulkan driver" << std::endl;
        return false;
    }
    window_size = framebuffer_size = size;
    ui::size = size;
    style::window::background = style::window::shader;
    if (!celosia_glfw::vulkan::create_device(nullptr) || !celosia_glfw::offscreen::create((int)size.x, (int)size.y) || !create_renderer()) {
        destroy();
        return false;
    }
    return true;
}

bool celosia::platform::poll() {
    if (!glfw_window)
        return true;
    ui::pace(frame_time);
    celosia_glfw::vulkan::wait_until_ready(); // drawing would wait for it, with input that's old by then
    if (const float wait = ui::wait_time(); wait > 0.f) {
        glfwWaitEventsTimeout(wait);
        ui::slept();
    }
    else
        glfwPollEvents();
    if (window_state() == window_normal && !iconified)
        normal_rect = window_rect();
    if (celosia_glfw::vulkan::swapchain_rebuild && !device_lost) {
        celosia_glfw::vulkan::resize_swapchain(glfw_window);
        ui::redraw(); // the frame it was noticed in may not have been shown
    }
    return !glfwWindowShouldClose(glfw_window);
}

void celosia::platform::wake() {
    if (glfw_window)
        glfwPostEmptyEvent();
}

void celosia::platform::new_frame() {
    ImGui_ImplVulkan_NewFrame();
}

ImVec2 celosia::platform::display_size() {
    return iconified ? ImVec2(0, 0) : window_size;
}

ImVec2 celosia::platform::framebuffer_scale() { // the last one known while the window is minimized
    static ImVec2 scale(1.f, 1.f);
    if (window_size.x > 0.f && window_size.y > 0.f && framebuffer_size.x > 0.f && framebuffer_size.y > 0.f)
        scale = framebuffer_size / window_size;
    return scale;
}

void celosia::platform::present() {
    if (device_lost)
        return;
    resources::fonts::upload();
    ImDrawData* draw_data = core::draw_data();
    if (draw_data->DisplaySize.x <= 0.0f || draw_data->DisplaySize.y <= 0.0f) // minimized
        return;
    effects::prepare(draw_data);
    celosia_glfw::vulkan::render(draw_data);
    celosia_glfw::vulkan::present();
}

static void destroy_device() { // with everything on it
    if (celosia_glfw::vulkan::device)
        vkDeviceWaitIdle(celosia_glfw::vulkan::device);
    celosia_glfw::textures::destroy();
    celosia_glfw::effect_renderer::destroy();
    if (backends) {
        ImGui_ImplVulkan_Shutdown();
        backends = false;
    }
    celosia_glfw::vulkan::destroy();
}

bool celosia::platform::renew_device() {
    destroy_device();
    return celosia_glfw::vulkan::create_device(glfw_window) && (glfw_window || celosia_glfw::offscreen::create((int)window_size.x, (int)window_size.y)) && create_renderer();
}

void celosia::platform::destroy() { // also cleans up after a create() that failed partway
    if (celosia_glfw::vulkan::device)
        vkDeviceWaitIdle(celosia_glfw::vulkan::device);
    resources::images::clear();
    resources::fonts::release();
    destroy_textures();
    destroy_device();
    device_lost = false;
    if (glfw_window) {
        show_preview({});
        glfwDestroyWindow(glfw_window);
        glfw_window = nullptr;
        iconified = maximized = full = false;
    }
    glfwTerminate();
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

static void input_callbacks(GLFWwindow* window) {
    glfwSetCursorPosCallback(window, [](GLFWwindow*, double x, double y) { celosia::input::add_mouse_pos(ImVec2((float)x, (float)y)); });
    glfwSetCursorEnterCallback(window, [](GLFWwindow* w, int entered) {
        if (entered) { // where it came in, the position callback only follows once it moves
            double x, y;
            glfwGetCursorPos(w, &x, &y);
            celosia::input::add_mouse_pos(ImVec2((float)x, (float)y));
        }
        else
            celosia::input::add_mouse_pos(ImVec2(-FLT_MAX, -FLT_MAX));
    });
    glfwSetMouseButtonCallback(window, [](GLFWwindow*, int button, int action, int) {
        const int ours = button == GLFW_MOUSE_BUTTON_LEFT ? celosia::input::left : button == GLFW_MOUSE_BUTTON_RIGHT ? celosia::input::right : button == GLFW_MOUSE_BUTTON_MIDDLE ? celosia::input::middle : -1;
        if (ours != -1)
            celosia::input::add_mouse_button(ours, action == GLFW_PRESS);
    });
    glfwSetScrollCallback(window, [](GLFWwindow*, double, double y) { celosia::input::add_wheel((float)y); });
    glfwSetKeyCallback(window, [](GLFWwindow*, int key, int scancode, int action, int) {
        int ours = celosia_key(key);
        if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z || key == GLFW_KEY_SEMICOLON || key == GLFW_KEY_COMMA) // glfw names keys by where they are on an us keyboard, ctrl+a is the key that types an a
            if (const char* name = glfwGetKeyName(key, scancode); name && name[0] >= 'a' && name[0] <= 'z' && !name[1])
                ours = name[0] - 'a' + 'A';
        if (ours != -1)
            celosia::input::add_key(ours, action != GLFW_RELEASE);
    });
    glfwSetCharCallback(window, [](GLFWwindow*, unsigned int character) { celosia::input::add_char(character); });
    int x, y, w, h;
    glfwGetWindowPos(window, &x, &y);
    window_pos = ImVec2((float)x, (float)y);
    glfwGetWindowSize(window, &w, &h);
    window_size = ImVec2((float)w, (float)h);
    glfwGetFramebufferSize(window, &w, &h);
    framebuffer_size = ImVec2((float)w, (float)h);
    glfwSetWindowPosCallback(window, [](GLFWwindow*, int x, int y) { window_pos = ImVec2((float)x, (float)y); });
    glfwSetWindowSizeCallback(window, [](GLFWwindow*, int w, int h) {
        window_size = ImVec2((float)w, (float)h);
        if (blurred && celosia::style::general::rounding_window > 0) // the area with round corners is as big as the window was
            celosia::platform::set_blur(true);
    });
    glfwSetFramebufferSizeCallback(window, [](GLFWwindow*, int w, int h) {
        framebuffer_size = ImVec2((float)w, (float)h);
        celosia_glfw::vulkan::swapchain_rebuild = true;
    });
    glfwSetWindowRefreshCallback(window, [](GLFWwindow*) { celosia::ui::redraw(); }); // what was on screen is gone
    glfwSetWindowIconifyCallback(window, [](GLFWwindow*, int now) { iconified = now != 0; });
    glfwSetWindowMaximizeCallback(window, [](GLFWwindow*, int now) { maximized = now != 0; });
    glfwSetWindowContentScaleCallback(window, [](GLFWwindow*, float now, float) { // it's on another monitor. never on x11, which has one scale
        celosia::style::set_scale(celosia::style::scale * now / content_scale); // ui::size too, the window follows
        content_scale = now;
    });
    glfwSetWindowFocusCallback(window, [](GLFWwindow* w, int focused) {
        celosia::input::add_focus(focused != 0);
        if (focused && glfwGetWindowAttrib(w, GLFW_HOVERED)) { // losing it forgot where the mouse is, a click may come before it moves
            double x, y;
            glfwGetCursorPos(w, &x, &y);
            celosia::input::add_mouse_pos(ImVec2((float)x, (float)y));
        }
    });
}

bool celosia::platform::key_held(int key) { // glfw only sees input aimed at its own window
    if (!glfw_window) // initialize::context() watches the mouse before create()
        return false;
    switch (key) {
    case keys::mouse_left: return glfwGetMouseButton(glfw_window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    case keys::mouse_right: return glfwGetMouseButton(glfw_window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    case keys::mouse_middle: return glfwGetMouseButton(glfw_window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
    case keys::shift: return glfwGetKey(glfw_window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS || glfwGetKey(glfw_window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
    case keys::control: return glfwGetKey(glfw_window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS || glfwGetKey(glfw_window, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS;
    case keys::alt: return glfwGetKey(glfw_window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS || glfwGetKey(glfw_window, GLFW_KEY_RIGHT_ALT) == GLFW_PRESS;
    }
    const int glfw = glfw_key(key);
    return glfw != -1 && glfwGetKey(glfw_window, glfw) == GLFW_PRESS;
}

ImVec2 celosia::platform::cursor_pos() { // asks the x server, glfw reports the cursor relative to the window and the window may just have moved
    if (!glfw_window)
        return ImVec2(-FLT_MAX, -FLT_MAX);
    double x, y;
    int window_x, window_y;
    glfwGetCursorPos(glfw_window, &x, &y);
    glfwGetWindowPos(glfw_window, &window_x, &window_y);
    return ImVec2((float)(window_x + x), (float)(window_y + y));
}

ImRect celosia::platform::window_rect() {
    return ImRect(window_pos, window_pos + window_size);
}

ImVec2 celosia::platform::screen_size() {
    const GLFWvidmode* mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
    return mode ? ImVec2((float)mode->width, (float)mode->height) : ImVec2(0, 0);
}

celosia::platform::t_screen celosia::platform::screen_at(ImVec2 pos) {
    t_screen screen;
    GLFWmonitor* monitor = monitor_at(pos);
    const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
    if (!mode)
        return screen;
    int x, y, width, height;
    glfwGetMonitorPos(monitor, &x, &y);
    screen.all = ImRect((float)x, (float)y, (float)(x + mode->width), (float)(y + mode->height));
    glfwGetMonitorWorkarea(monitor, &x, &y, &width, &height);
    screen.work = ImRect((float)x, (float)y, (float)(x + width), (float)(y + height));
    return screen;
}

ImVec2 celosia::platform::size_before_snap() { return ImVec2(0.f, 0.f); } // the window manager gives it back itself

void celosia::platform::move(ImVec2 pos) {
    if (glfw_window)
        glfwSetWindowPos(glfw_window, (int)pos.x, (int)pos.y);
}

void celosia::platform::resize(ImVec2 size) {
    if (glfw_window && window_state() == window_normal && (size.x != window_size.x || size.y != window_size.y))
        glfwSetWindowSize(glfw_window, (int)size.x, (int)size.y);
}

void celosia::platform::set_window_rect(ImRect rect) {
    if (!glfw_window || celosia_glfw::x11::place(glfw_window, rect))
        return;
    glfwSetWindowPos(glfw_window, (int)rect.Min.x, (int)rect.Min.y);
    glfwSetWindowSize(glfw_window, (int)rect.GetWidth(), (int)rect.GetHeight());
}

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
    GLFWmonitor* monitor = monitor_at(window_rect().GetCenter());
    const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
    if (!mode)
        return;
    full = true;
    glfwSetWindowMonitor(glfw_window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
}

void celosia::platform::restore() {
    if (!glfw_window)
        return;
    if (full) {
        full = false;
        glfwSetWindowMonitor(glfw_window, nullptr, (int)normal_rect.Min.x, (int)normal_rect.Min.y, (int)normal_rect.GetWidth(), (int)normal_rect.GetHeight(), GLFW_DONT_CARE);
    }
    else {
        glfwRestoreWindow(glfw_window);
        if (iconified) // gnome doesn't take that for a minimized one
            glfwFocusWindow(glfw_window);
    }
}

void celosia::platform::minimize() {
    if (glfw_window)
        glfwIconifyWindow(glfw_window);
}

void celosia::platform::close() {
    if (glfw_window)
        glfwSetWindowShouldClose(glfw_window, GLFW_TRUE);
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

static std::string offscreen_clipboard; // tests don't touch the user's

std::string celosia::platform::clipboard() {
    if (!glfw_window)
        return offscreen_clipboard;
    const char* text = glfwGetClipboardString(glfw_window); // null when there's no text in it
    return text ? text : "";
}

void celosia::platform::set_clipboard(const std::string& text) {
    if (glfw_window)
        glfwSetClipboardString(glfw_window, text.c_str());
    else
        offscreen_clipboard = text;
}

void celosia::platform::set_cursor(ui::e_cursor cursor) {
    static GLFWcursor* made[ui::cursor_resize_up + 1] = {}; // glfwTerminate() frees them
    const int shapes[] = { 0, GLFW_IBEAM_CURSOR, GLFW_RESIZE_EW_CURSOR, GLFW_RESIZE_NS_CURSOR, GLFW_RESIZE_NWSE_CURSOR, GLFW_RESIZE_NESW_CURSOR };
    if (!glfw_window)
        return;
    if (!made[cursor] && shapes[cursor]) {
        glfwSetErrorCallback(nullptr); // not every cursor theme has the diagonal ones, the horizontal one does for them
        made[cursor] = glfwCreateStandardCursor(shapes[cursor]);
        if (!made[cursor])
            made[cursor] = glfwCreateStandardCursor(GLFW_RESIZE_EW_CURSOR);
        glfwSetErrorCallback(error_callback);
    }
    glfwSetCursor(glfw_window, made[cursor]);
}

// glfw passes on what an input method typed, which shows what it's putting together in a window of its own
void celosia::platform::set_text_input(const ImRect*) {}
void celosia::platform::end_composition() {}

const celosia::platform::t_preferences& celosia::platform::preferences() {
    static const t_preferences none;
    return none;
}
void celosia::platform::describe(const accessibility::t_tree&, const accessibility::t_tree&) {}
void celosia::platform::announce(const char*, bool) {}

bool celosia::platform::blur_supported() { // only known after create(), the compositor is asked once
    return blur;
}

void celosia::platform::set_blur(bool enabled) {
    blurred = enabled;
    if (glfw_window)
        celosia_glfw::x11::set_blur(glfw_window, enabled && blur, style::window::rounding());
}
