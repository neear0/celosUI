#include "../ui.h"

// toggle(): an on/off switch, a rounded track with a knob that slides across, the label after it. off, the track is faint
// in the text color like a slider's; on, it fills in the accent and the knob takes the text color that stands out on it

bool celosia::widgets::toggle(const char* label, bool* v) {
    const ImVec2 padding = style::frame::size_padding, inner = style::general::inner_spacing;
    const ImGuiID id = core::id(label);
    const ImVec2 label_size = celosia::render::text::size(label, celosia::render::text::label_end(label));
    const style::t_look::t_toggle& look = style::themes::active.toggle;
    const float frame_height = core::frame_height();
    const float height = IM_TRUNC(frame_height * look.height), width = IM_TRUNC(height * look.width);
    const ImVec2 pos = core::cursor();
    const ImRect total(pos, pos + ImVec2(width + (label_size.x > 0.f ? inner.x + label_size.x : 0.f), frame_height));
    core::layout(total, padding.y);
    const bool visible = core::add(total, id);
    accessibility::item(accessibility::e_role::toggle, label, { .state = *v ? accessibility::state_on : 0u });
    if (!visible)
        return false;

    bool hovered, held;
    const bool pressed = core::button(total, id, &hovered, &held);
    if (pressed)
        *v = !*v;

    ImDrawList* drawlist = core::drawlist();
    const float scale = celosia::style::scale;
    const ImRect track(ImVec2(pos.x, pos.y + (frame_height - height) * 0.5f), ImVec2(pos.x + width, pos.y + (frame_height + height) * 0.5f));
    const float radius = height * 0.5f;

    const float on = celosia::animations::set(celosia::animations::key("toggle_on", id), *v ? 1.f : 0.f, look.speed);
    if (style::drawing::toggle) {
        t_item custom = item(id, label, total, track, hovered, held);
        custom.amount = on;
        style::drawing::toggle(custom);
        return pressed;
    }
    const float hover = celosia::animations::set(celosia::animations::key("toggle_hover", id), hovered ? 1.f : 0.f, celosia::style::themes::active.color_speed);
    const ImVec4 off_track = ImLerp(look.track.idle.get(), look.track.get(true, held).get(), hover);
    if (on > 0.01f && !celosia::style::fills::accent.has_edge()) { // glows in the accent while it's on, a little more when hovered
        ImVec4 glow = ImLerp(look.glow.get(), look.glow_hovered.get(), hover);
        glow.w *= on;
        celosia::effects::glow(drawlist, track.Min, track.Max, ImColor(glow), radius, look.glow_size * scale);
    }
    if (celosia::style::fills::accent) { // fades in over the faint track
        drawlist->AddRectFilled(track.Min, track.Max, ImColor(off_track), radius);
        if (on > 0.01f)
            celosia::effects::draw(drawlist, track.Min, track.Max, celosia::style::fills::accent, { radius, hover, held ? 1.f : 0.f, on });
    }
    else
        drawlist->AddRectFilled(track.Min, track.Max, ImColor(ImLerp(off_track, look.track_on.get(), on)), radius);

    const float knob_radius = radius - look.knob_gap * scale;
    const ImVec2 knob(ImLerp(track.Min.x + radius, track.Max.x - radius, on), track.GetCenter().y);
    const ImVec4 knob_color = ImLerp(look.knob.get(), look.knob_on.get(), on);
    drawlist->AddCircleFilled(knob, knob_radius * (held ? look.knob_held : 1.f), ImColor(knob_color));

    if (label_size.x > 0.f)
        celosia::render::text::draw(core::drawlist(), ImVec2(track.Max.x + inner.x, pos.y + (frame_height - label_size.y) * 0.5f), look.text, label, celosia::render::text::label_end(label));

    return pressed;
}
