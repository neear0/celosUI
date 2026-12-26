#include "../ui.h"

// toggle(): an on/off switch, a rounded track with a knob that slides across, the label after it. off, the track is faint
// in the text color like a slider's; on, it fills in the accent and the knob takes the text color that stands out on it

bool celosia::widgets::toggle(const char* label, bool* v) {
    const t_vec2 padding = style::frame::size_padding, inner = style::general::inner_spacing;
    const t_id id = core::id(label);
    const t_vec2 label_size = celosia::render::text::size(label, celosia::render::text::label_end(label));
    const style::t_look::t_toggle& look = style::themes::active.toggle;
    const float frame_height = core::frame_height();
    const float height = whole(frame_height * look.height), width = whole(height * look.width);
    const t_vec2 pos = core::cursor();
    const t_rect total(pos, pos + t_vec2(width + (label_size.x > 0.f ? inner.x + label_size.x : 0.f), frame_height));
    core::layout(total, padding.y);
    const bool visible = core::add(total, id);
    accessibility::item(accessibility::e_role::toggle, label, { .state = *v ? accessibility::state_on : 0u });
    if (!visible)
        return false;

    bool hovered, held;
    const bool pressed = core::button(total, id, &hovered, &held);
    if (pressed)
        *v = !*v;

    t_drawlist* drawlist = core::drawlist();
    const float scale = celosia::style::scale;
    const t_rect track(t_vec2(pos.x, pos.y + (frame_height - height) * 0.5f), t_vec2(pos.x + width, pos.y + (frame_height + height) * 0.5f));
    const float radius = height * 0.5f;

    const float on = celosia::animations::set(celosia::animations::key("toggle_on", id), *v ? 1.f : 0.f, look.speed);
    if (style::drawing::toggle) {
        t_item custom = item(id, label, total, track, hovered, held);
        custom.amount = on;
        style::drawing::toggle(custom);
        return pressed;
    }
    const float hover = celosia::animations::set(celosia::animations::key("toggle_hover", id), hovered ? 1.f : 0.f, celosia::style::themes::active.color_speed);
    const t_vec4 off_track = lerp(look.track.idle.get(), look.track.get(true, held).get(), hover);
    if (on > 0.01f && !celosia::style::fills::accent.has_edge()) { // glows in the accent while it's on, a little more when hovered
        t_vec4 glow = lerp(look.glow.get(), look.glow_hovered.get(), hover);
        glow.w *= on;
        celosia::effects::glow(drawlist, track.min, track.max, t_color(glow), radius, look.glow_size * scale);
    }
    if (celosia::style::fills::accent) { // fades in over the faint track
        drawlist->fill_rect(track.min, track.max, t_color(off_track), radius);
        if (on > 0.01f)
            celosia::effects::draw(drawlist, track.min, track.max, celosia::style::fills::accent, { radius, hover, held ? 1.f : 0.f, on, look.track_on.get() });
    }
    else
        drawlist->fill_rect(track.min, track.max, t_color(lerp(off_track, look.track_on.get(), on)), radius);

    const float knob_radius = radius - look.knob_gap * scale;
    const t_vec2 knob(lerp(track.min.x + radius, track.max.x - radius, on), track.center().y);
    const t_vec4 knob_color = lerp(look.knob.get(), look.knob_on.get(), on);
    drawlist->fill_circle(knob, knob_radius * (held ? look.knob_held : 1.f), t_color(knob_color));

    if (label_size.x > 0.f)
        celosia::render::text::draw(core::drawlist(), t_vec2(track.max.x + inner.x, pos.y + (frame_height - label_size.y) * 0.5f), look.text, label, celosia::render::text::label_end(label));

    return pressed;
}
