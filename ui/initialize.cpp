#include "ui.h"

void celosia::initialize::context() {
    style::themes::initialize();
    style::themes::set(style::themes::dark, true);

    // platform::create() switches style::window::background to the shader when nothing can blur the desktop
}

void celosia::initialize::destroy() {
}

static t_vec2 last_size; // of the window, ui::size is something else when the app or set_scale() changed it
static double last_begun = 0.0; // the last frame of any of the app's windows

void celosia::ui::begin() {
    its_thread = true;
    if (core::costs::counting)
        core::costs::begin();
    static const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (core::trial) // it stands still
        delta_time = 0.f;
    else if (fixed_step > 0.f) { // the other windows go along with the first one
        delta_time = fixed_step;
        time += fixed_step;
        shared_step = windows::is_first() ? 1.f : 0.f;
    }
    else {
        delta_time = step_after(time > 0.0 && now > time ? (float)(now - time) : 1.f / 60.f); // the first frame has nothing to measure against
        shared_step = now > time && last_begun > time ? (float)((now - last_begun) / (now - time)) : 1.f;
        time = last_begun = now;
    }
    inputsystem::refresh();
    input::new_frame();
    window::follow_mouse();
    if (last_size.x > 0.f && (size.x != last_size.x || size.y != last_size.y))
        platform::resize(size);
    display_size = platform::display_size();
    if (display_size.x > 0.f && display_size.y > 0.f) // while it's minimized the ui keeps its size
        size = last_size = display_size;
    framebuffer_scale = platform::framebuffer_scale();

    cursor = cursor_arrow;
    platform::maximize_button = {};
    accessibility::new_frame();
    effects::new_frame();
    style::themes::update();

    platform::recover_device();
    platform::new_frame();
    resources::fonts::new_frame(); // core needs its texture
    core::new_frame();
    animations::new_frame();
#ifdef CELOSUI_DEBUG
    tools::follow_key();
#endif
}

void celosia::ui::end() {
    core::end_frame();
    show();
}

static const celosia::ui::t_kept kept(last_size, celosia::platform::maximize_button);
static const celosia::ui::t_kept shared(celosia::ui::of_app, last_begun);
