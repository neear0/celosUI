#include "../ui.h"

static void draw(ImGuiID id, const ImRect bb, const char* label, ImVec2 label_size, bool hovered, bool held) {
    const celosia::style::t_look::t_button& look = celosia::style::themes::active.button;
    const float rounding = (float)celosia::style::general::rounding;
    const ImVec2 padding = celosia::style::frame::size_padding;
    const float glow = celosia::animations::set(celosia::animations::key("button_glow", id), hovered ? 1.f : 0.f);
    const bool edge = !celosia::style::fills::button.has_edge();
    if (edge && glow > 0.01f) { // hovered buttons glow faintly in the accent
        ImVec4 color = look.glow.get();
        color.w *= glow;
        celosia::effects::glow(celosia::core::drawlist(), bb.Min, bb.Max, ImColor(color), rounding, look.glow_size * celosia::style::scale);
    }

    const bool pushed = held && hovered;
    const float press = celosia::style::fills::button ? celosia::animations::set(celosia::animations::key("button_held", id), held ? 1.f : 0.f, celosia::style::themes::active.color_speed) : 0.f;
    if (!celosia::effects::draw(celosia::core::drawlist(), bb.Min, bb.Max, celosia::style::fills::button, { rounding, glow, press }))
        celosia::widgets::render_frame_animated(id, bb.Min, bb.Max, look.fill.get(hovered, pushed), rounding);
    if (edge)
        celosia::widgets::render_frame_border_animated(id, bb.Min, bb.Max, look.border.get(hovered, pushed), rounding);
    celosia::render::text::draw_aligned(celosia::core::drawlist(), bb.Min + padding, bb.Max - padding, ImVec2(0.5f, 0.5f), look.text, label, celosia::render::text::label_end(label), &label_size, &bb);
}

bool celosia::widgets::button(const char* label, const ImVec2& size_arg) {
    const ImVec2 padding = style::frame::size_padding;
    const ImGuiID id = core::id(label);
    const ImVec2 label_size = celosia::render::text::size(label, celosia::render::text::label_end(label));

    const ImVec2 pos = core::cursor();
    const ImVec2 size = core::item_size(size_arg, core::fill_width(label_size.x + padding.x * 2.0f), label_size.y + padding.y * 2.0f);

    const ImRect bb(pos, ImVec2(pos.x + size.x, pos.y + size.y));
    core::layout(size, padding.y);
    const bool visible = core::add(bb, id);
    accessibility::item(accessibility::e_role::button, label);
    if (!visible)
        return false;

    bool hovered, held;
    const bool pressed = core::button(bb, id, &hovered, &held);

    if (style::drawing::button)
        style::drawing::button(item(id, label, bb, bb, hovered, held));
    else
        draw(id, bb, label, label_size, hovered, held);
    return pressed;
}
