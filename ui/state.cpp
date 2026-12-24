#include "ui.h"

// ui::t_state, and the globals of the headers that a ui has its own of. what a .cpp file keeps is listed at its end

using namespace celosia;

static std::vector<const ui::t_part*>& parts() { // made when the first one is, whichever file that's in
    static std::vector<const ui::t_part*> list;
    return list;
}

ui::t_part::t_part() { parts().push_back(this); }

void ui::t_state::change_places() {
    slots.resize(parts().size());
    for (size_t i = 0; i < slots.size(); i++) {
        if (!slots[i])
            slots[i] = parts()[i]->make();
        parts()[i]->swap(*slots[i]);
    }
}

ui::within::within(t_state& state) : state(state) {
    IM_ASSERT(!core::surface() && "between frames, not while one is built");
    IM_ASSERT(!state.inside && "it's the one being worked with already");
    state.inside = true;
    const bool is_new = state.slots.empty();
    const float scale = style::scale;
    const auto background = style::window::background;
    state.change_places();
    if (is_new) { // the screen and the system decide on these, not the app
        style::window::background = background;
        style::set_scale(scale);
        style::themes::set(style::themes::dark, true);
    }
}

ui::within::~within() {
    IM_ASSERT(!core::surface() && "its frame isn't finished");
    state.change_places();
    state.inside = false;
}

static const ui::t_kept window(variables::title, ui::size, ui::active, ui::time, ui::delta_time, ui::display_size, ui::framebuffer_scale, ui::cursor, ui::tab_active, ui::tab_current, ui::idle_interval,
    inputsystem::registry::watched, inputsystem::registry::state, inputsystem::registry::previous, animations::values, animations::delta_time, effects::time);
static const ui::t_kept values(variables::config::ints, variables::config::floats, variables::config::bools, variables::config::vec2, variables::config::strings,
    variables::temporary::ints, variables::temporary::floats, variables::temporary::bools, variables::temporary::vec2, variables::temporary::strings);
static const ui::t_kept items(core::last, core::disabled, core::keyboard_nav, core::reached, render::tab_content, render::groupbox::room, render::groupbox::index);
static const ui::t_kept sizes(style::scale, style::opacity, style::general::rounding, style::general::rounding_window, style::general::rounding_popup, style::general::scroll_speed, style::general::scroll_multiplier,
    style::general::padding, style::general::spacing, style::general::inner_spacing, style::general::popup_margin, style::scrollbar::width, style::scrollbar::rounding, style::scrollbar::grab_min,
    style::layout::gap, style::layout::align, style::titlebar::height, style::titlebar::button_size, style::titlebar::buttons, style::titlebar::padding, style::sidebar::width,
    style::frame::size_padding, style::frame::border_size, style::frame::tab_switch_animation_max, style::frame::tab_switch_out, style::frame::tab_switch_in,
    style::groupbox::height, style::groupbox::padding, style::groupbox::title_style);
static const ui::t_kept look(style::general::main_color, style::general::accent, style::window::background, style::window::noise, style::window::glass_blur, style::window::glass_opacity, style::window::resize_edge,
    style::themes::active, style::themes::lerp_speed, style::tones::colors,
    style::fills::window, style::fills::panel, style::fills::popup, style::fills::title, style::fills::button, style::fills::tab, style::fills::frame, style::fills::accent,
    style::drawing::button, style::drawing::tab, style::drawing::checkbox, style::drawing::toggle, style::drawing::slider, style::drawing::combo);
