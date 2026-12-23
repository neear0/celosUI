#include "../ui.h"

// slider_float(): a thin track filled in the accent up to the value, with a knob that grows and glows while it's
// hovered or dragged, the value at the end of the track and the label after it

bool celosia::widgets::slider_float(const char* label, float* v, float min, float max, const char* format) {
    const ImVec2 padding = style::frame::size_padding, inner = style::general::inner_spacing;
    const ImGuiID id = core::id(label);
    const ImVec2 label_size = celosia::render::text::size(label, celosia::render::text::label_end(label));
    const ImVec2 pos = core::cursor();
    const ImRect frame(pos, pos + ImVec2(core::item_width(label_size.x), core::frame_height())); // as wide and tall as a combo
    const ImRect total(pos, frame.Max + ImVec2(label_size.x > 0.f ? inner.x + label_size.x : 0.f, 0.f));
    core::layout(total, padding.y);
    const bool visible = core::add(total, id);
    if (accessibility::active) {
        char value[64];
        ImFormatString(value, IM_ARRAYSIZE(value), format, *v);
        accessibility::item(accessibility::e_role::slider, label, { .value = value, .amount = *v, .min = ImMin(min, max), .max = ImMax(min, max), .step = fabsf(max - min) * 0.01f });
    }
    if (!visible)
        return false;

    // the track leaves room for the widest value, so it doesn't change length while the value's text does
    char value_text[64];
    ImFormatString(value_text, IM_ARRAYSIZE(value_text), format, min);
    float value_width = celosia::render::text::size(value_text).x;
    ImFormatString(value_text, IM_ARRAYSIZE(value_text), format, max);
    value_width = ImMax(value_width, celosia::render::text::size(value_text).x);
    ImFormatString(value_text, IM_ARRAYSIZE(value_text), format, *v);

    const style::t_look::t_slider& look = style::themes::active.slider;
    const float scale = celosia::style::scale;
    const float knob_radius = look.knob_size_held * scale; // while held, smaller otherwise
    const float track_min = frame.Min.x + knob_radius;
    const float track_max = ImMax(track_min, frame.Max.x - value_width - inner.x * 2.f - knob_radius);

    bool hovered, held;
    core::button(frame, id, &hovered, &held);
    bool changed = false;
    // the keyboard steps it by a hundredth of its range, a tenth with shift
    const float key_step = (max - min) * (input::key_down(keys::shift) ? 0.1f : 0.01f);
    const float steps = (core::focus_key(id, keys::right) ? 1.f : 0.f) - (core::focus_key(id, keys::left) ? 1.f : 0.f);
    if (steps != 0.f) { // a value outside of the range stays as it is until it's moved
        const float value = ImClamp(*v + steps * key_step, ImMin(min, max), ImMax(min, max));
        if (value != *v) {
            *v = value;
            changed = true;
        }
    }
    if (double given; accessibility::given_number(id, &given)) {
        const float value = ImClamp((float)given, ImMin(min, max), ImMax(min, max));
        changed |= value != *v;
        *v = value;
    }
    if (held && track_max > track_min) { // the value follows the cursor while the slider is held, also outside of it
        const float value = ImLerp(min, max, ImSaturate((input::mouse_pos().x - track_min) / (track_max - track_min)));
        if (value != *v) {
            *v = value;
            changed = true;
        }
    }

    ImDrawList* drawlist = core::drawlist();
    const float t = max > min ? ImSaturate((*v - min) / (max - min)) : 0.f;
    if (style::drawing::slider) {
        t_item custom = item(id, label, total, ImRect(track_min, frame.Min.y, track_max, frame.Max.y), hovered, held);
        custom.amount = t;
        ImFormatString(value_text, IM_ARRAYSIZE(value_text), format, *v);
        custom.value = value_text;
        style::drawing::slider(custom);
        return changed;
    }
    const ImVec2 knob(ImLerp(track_min, track_max, t), frame.GetCenter().y);
    const float grow = celosia::animations::set(celosia::animations::key("slider_knob", id), held ? 1.f : hovered ? 0.6f : 0.f);
    const float radius = ImLerp(look.knob_size * scale, knob_radius, grow);

    // the track in the text color, faint, so it shows over the os blur and on both themes
    const float track_half = look.track_height * 0.5f * scale;
    const ImColor track = celosia::animations::set(celosia::animations::key("slider_track", id), look.track.get(hovered, held).get());
    drawlist->AddRectFilled(ImVec2(track_min, knob.y - track_half), ImVec2(track_max, knob.y + track_half), track, track_half);
    if (!celosia::effects::draw(drawlist, ImVec2(track_min, knob.y - track_half), ImVec2(knob.x, knob.y + track_half), celosia::style::fills::accent, { track_half, grow, held ? 1.f : 0.f }))
        drawlist->AddRectFilled(ImVec2(track_min, knob.y - track_half), ImVec2(knob.x, knob.y + track_half), look.fill, track_half);

    if (grow > 0.01f) { // glows in the accent like a hovered button
        ImVec4 glow = look.glow.get();
        glow.w *= grow;
        celosia::effects::glow(drawlist, knob - ImVec2(radius, radius), knob + ImVec2(radius, radius), ImColor(glow), radius, look.glow_size * scale);
    }
    drawlist->AddCircleFilled(knob, radius, look.knob);
    drawlist->AddCircle(knob, radius, look.knob_border, 0, look.knob_border_size * scale);

    const ImVec2 value_size = celosia::render::text::size(value_text);
    celosia::render::text::draw(core::drawlist(), ImVec2(frame.Max.x - value_size.x, knob.y - value_size.y * 0.5f), look.value, value_text);
    if (label_size.x > 0.f)
        celosia::render::text::draw(core::drawlist(), ImVec2(frame.Max.x + inner.x, knob.y - label_size.y * 0.5f), look.text, label, celosia::render::text::label_end(label));

    return changed;
}
