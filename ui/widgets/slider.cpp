#include "../ui.h"

// slider_float(): a thin track filled in the accent up to the value, with a knob that grows and glows while it's
// hovered or dragged, the value at the end of the track and the label after it

bool celosia::widgets::slider_float(const char* label, float* v, float min, float max, const char* format) {
    const t_vec2 padding = style::frame::size_padding, inner = style::general::inner_spacing;
    const t_id id = core::id(label);
    const t_vec2 label_size = celosia::render::text::size(label, celosia::render::text::label_end(label));
    const t_vec2 pos = core::cursor();
    const t_rect frame(pos, pos + t_vec2(core::item_width(label_size.x), core::frame_height())); // as wide and tall as a combo
    const t_rect total(pos, frame.max + t_vec2(label_size.x > 0.f ? inner.x + label_size.x : 0.f, 0.f));
    core::layout(total, padding.y);
    const bool visible = core::add(total, id);
    if (accessibility::active) {
        char value[64];
        snprintf(value, count(value), format, *v);
        accessibility::item(accessibility::e_role::slider, label, { .value = value, .amount = *v, .min = smaller(min, max), .max = larger(min, max), .step = fabsf(max - min) * 0.01f });
    }
    if (!visible)
        return false;

    // the track leaves room for the widest value, so it doesn't change length while the value's text does
    char value_text[64];
    snprintf(value_text, count(value_text), format, min);
    float value_width = celosia::render::text::size(value_text).x;
    snprintf(value_text, count(value_text), format, max);
    value_width = larger(value_width, celosia::render::text::size(value_text).x);
    snprintf(value_text, count(value_text), format, *v);

    const style::t_look::t_slider& look = style::themes::active.slider;
    const float scale = celosia::style::scale;
    const float knob_radius = look.knob_size_held * scale; // while held, smaller otherwise
    const float track_min = frame.min.x + knob_radius;
    const float track_max = larger(track_min, frame.max.x - value_width - inner.x * 2.f - knob_radius);

    bool hovered, held;
    core::button(frame, id, &hovered, &held, core::item_moves);
    bool changed = false;
    changed |= core::step_value(id, v, min, max, (max - min) * 0.01f);
    if (double given; accessibility::given_number(id, &given)) {
        const float value = clamp((float)given, smaller(min, max), larger(min, max));
        changed |= value != *v;
        *v = value;
    }
    if (held && track_max > track_min) { // the value follows the cursor while the slider is held, also outside of it
        const float value = lerp(min, max, saturate((input::mouse_pos().x - track_min) / (track_max - track_min)));
        if (value != *v) {
            *v = value;
            changed = true;
        }
    }

    t_drawlist* drawlist = core::drawlist();
    const float t = max > min ? saturate((*v - min) / (max - min)) : 0.f;
    if (style::drawing::slider) {
        t_item custom = item(id, label, total, t_rect(track_min, frame.min.y, track_max, frame.max.y), hovered, held);
        custom.amount = t;
        snprintf(value_text, count(value_text), format, *v);
        custom.value = value_text;
        style::drawing::slider(custom);
        return changed;
    }
    const t_vec2 knob(lerp(track_min, track_max, t), frame.center().y);
    const float grow = celosia::animations::set(celosia::animations::key("slider_knob", id), held ? 1.f : hovered ? 0.6f : 0.f);
    const float radius = lerp(look.knob_size * scale, knob_radius, grow);

    // the track in the text color, faint, so it shows over the os blur and on both themes
    const float track_half = look.track_height * 0.5f * scale;
    const t_color track = celosia::animations::set(celosia::animations::key("slider_track", id), look.track.get(hovered, held).get());
    drawlist->fill_rect(t_vec2(track_min, knob.y - track_half), t_vec2(track_max, knob.y + track_half), track, track_half);
    if (!celosia::effects::draw(drawlist, t_vec2(track_min, knob.y - track_half), t_vec2(knob.x, knob.y + track_half), celosia::style::fills::accent, { track_half, grow, held ? 1.f : 0.f, 1.f, look.fill.get() }))
        drawlist->fill_rect(t_vec2(track_min, knob.y - track_half), t_vec2(knob.x, knob.y + track_half), look.fill, track_half);

    if (grow > 0.01f) { // glows in the accent like a hovered button
        t_vec4 glow = look.glow.get();
        glow.w *= grow;
        celosia::effects::glow(drawlist, knob - t_vec2(radius, radius), knob + t_vec2(radius, radius), t_color(glow), radius, look.glow_size * scale);
    }
    drawlist->fill_circle(knob, radius, look.knob);
    drawlist->circle(knob, radius, look.knob_border, look.knob_border_size * scale);

    const t_vec2 value_size = celosia::render::text::size(value_text);
    celosia::render::text::draw(core::drawlist(), t_vec2(frame.max.x - value_size.x, knob.y - value_size.y * 0.5f), look.value, value_text);
    if (label_size.x > 0.f)
        celosia::render::text::draw(core::drawlist(), t_vec2(frame.max.x + inner.x, knob.y - label_size.y * 0.5f), look.text, label, celosia::render::text::label_end(label));

    return changed;
}
