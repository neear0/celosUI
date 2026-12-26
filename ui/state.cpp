#include "ui.h"

// ui::t_state, and the globals of the headers that a ui has its own of. what a .cpp file keeps is listed at its end

using namespace celosia;

static std::vector<const ui::t_part*>& parts() { // made when the first one is, whichever file that's in
    static std::vector<const ui::t_part*> list;
    return list;
}

ui::t_part::t_part(e_whose whose) : whose(whose) { parts().push_back(this); }

void ui::swap_bytes(void* a, void* b, size_t size) {
    unsigned char kept[2048];
    for (size_t at = 0; at < size; at += sizeof(kept)) {
        const size_t part = smaller(sizeof(kept), size - at);
        char* const one = (char*)a + at, * const other = (char*)b + at;
        if (memcmp(one, other, part) == 0) // most of what a theme says about the widgets is the same in another one
            continue;
        memcpy(kept, one, part);
        memcpy(one, other, part);
        memcpy(other, kept, part);
    }
}

void ui::t_state::change_places() {
    slots.resize(parts().size());
    for (size_t i = 0; i < slots.size(); i++) {
        const t_part& part = *parts()[i];
        if (has_window ? part.whose == of_app || (part.whose == of_look && !own_look) : part.whose == of_window)
            continue;
        if (!slots[i])
            slots[i] = part.make();
        part.swap(*slots[i]);
    }
}

static ui::t_state* innermost = nullptr; // the one being worked with, null is the one outside of all

void ui::t_state::enter() {
    const bool is_new = slots.empty();
    const float scale = style::scale;
    outer = innermost;
    innermost = this;
    change_places();
    if (has_window && !own_look) { // the app's windows can be on monitors that aren't scaled the same
        if (is_new)
            style::scale = scale;
        style::follow_scale(scale);
    }
}

void ui::t_state::leave() {
    const float scale = style::scale;
    change_places();
    innermost = outer;
    if (has_window && !own_look)
        style::follow_scale(scale);
}

ui::within::within(t_state& state) : state(state) {
    assert(!core::surface() && "between frames, not while one is built");
    assert(!state.inside && "it's the one being worked with already");
    state.inside = true;
    const bool is_new = state.slots.empty();
    const float scale = style::scale;
    const auto background = style::window::background;
    state.enter();
    if (is_new && (!state.has_window || state.own_look)) { // the screen and the system decide on these, not the app
        style::window::background = background;
        style::set_scale(scale);
        style::themes::set(style::themes::dark, true);
    }
}

ui::within::~within() {
    assert(!core::surface() && "its frame isn't finished");
    state.leave();
    state.inside = false;
}

void ui::t_state::enter_again(const t_state* until) { // after the ones it was in
    if (this == until)
        return;
    if (outer)
        outer->enter_again(until);
    enter();
}

ui::t_state* ui::meanwhile::first() { // the ui the app's other windows are opened from. it's the one being worked with when that's none of them
    t_state* found = innermost;
    for (t_state* state = innermost; state; state = state->outer)
        if (state->has_window)
            found = state->outer;
    return found;
}

ui::meanwhile::meanwhile(t_state* of) : state(of ? of : first()), before(innermost), common(innermost) {
    while (common && common != state)
        common = common->outer;
    while (innermost != common)
        innermost->leave();
    if (state != common)
        state->enter();
}

ui::meanwhile::~meanwhile() {
    if (state != common)
        state->leave();
    if (before != common)
        before->enter_again(common);
}

static const ui::t_kept window(variables::title, ui::size, ui::active, ui::time, ui::delta_time, ui::display_size, ui::framebuffer_scale, ui::cursor, ui::tab_active, ui::tab_current,
    inputsystem::registry::watched, inputsystem::registry::state, inputsystem::registry::previous, animations::values, animations::delta_time, effects::time);
static const ui::t_kept items(core::last, core::disabled, core::reached, render::tab_content, render::groupbox::room, render::groupbox::index, style::scale, style::opacity);
static const ui::t_kept values(ui::of_app, variables::config::ints, variables::config::floats, variables::config::bools, variables::config::vec2, variables::config::strings,
    variables::temporary::ints, variables::temporary::floats, variables::temporary::bools, variables::temporary::vec2, variables::temporary::strings, ui::idle_interval, ui::right_to_left, core::keyboard_nav);
static const ui::t_kept sizes(ui::of_look, style::general::rounding, style::general::rounding_window, style::general::rounding_popup, style::general::scroll_speed, style::general::scroll_multiplier, style::general::scroll_friction,
    style::general::padding, style::general::spacing, style::general::inner_spacing, style::general::popup_margin, style::scrollbar::width, style::scrollbar::rounding, style::scrollbar::grab_min,
    style::layout::gap, style::layout::align, style::titlebar::height, style::titlebar::button_size, style::titlebar::buttons, style::titlebar::padding, style::sidebar::width,
    style::frame::size_padding, style::frame::border_size, style::frame::tab_switch_animation_max, style::frame::tab_switch_out, style::frame::tab_switch_in,
    style::groupbox::height, style::groupbox::padding, style::groupbox::title_style);
static const ui::t_kept look(ui::of_look, style::general::main_color, style::general::accent, style::window::background, style::window::noise, style::window::glass_blur, style::window::glass_opacity, style::window::resize_edge,
    style::themes::active, style::themes::lerp_speed, style::tones::colors,
    style::fills::window, style::fills::panel, style::fills::popup, style::fills::title, style::fills::button, style::fills::tab, style::fills::frame, style::fills::accent,
    style::drawing::button, style::drawing::tab, style::drawing::checkbox, style::drawing::toggle, style::drawing::slider, style::drawing::combo);
static const ui::t_kept window_options(ui::of_window, platform::resizable, platform::snapping, platform::min_size, platform::topmost);
