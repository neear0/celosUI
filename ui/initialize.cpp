#include "ui.h"

void celosia::initialize::context() {
    ImGui::CreateContext(); // the renderers keep their state in it

    style::themes::initialize();
    style::themes::set(style::themes::dark, true);

    // platform::create() switches style::window::background to the shader when nothing can blur the desktop
}

void celosia::initialize::destroy() {
    ImGui::DestroyContext();
}

static ImVec2 last_size; // of the window, ui::size is something else when the app or set_scale() changed it

void celosia::ui::begin() {
    static const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (fixed_step > 0.f) {
        delta_time = fixed_step;
        time += fixed_step;
    }
    else {
        delta_time = step_after(time > 0.0 && now > time ? (float)(now - time) : 1.f / 60.f); // the first frame has nothing to measure against
        time = now;
    }
    if (last_size.x > 0.f && (size.x != last_size.x || size.y != last_size.y))
        platform::resize(size);
    display_size = platform::display_size();
    if (display_size.x > 0.f && display_size.y > 0.f) // while it's minimized the ui keeps its size
        size = last_size = display_size;
    framebuffer_scale = platform::framebuffer_scale();

    cursor = cursor_arrow;
    platform::maximize_button = {};
    inputsystem::refresh();
    input::new_frame();
    accessibility::new_frame();
    effects::new_frame();
    style::themes::update();

    platform::recover_device();
    platform::new_frame();
    resources::fonts::new_frame(); // core needs its texture
    core::new_frame();
    animations::new_frame();
}

void celosia::ui::end() {
    core::end_frame();
    show();
}

static const celosia::ui::t_kept kept(last_size, celosia::platform::maximize_button);
