#include "../ui.h"

bool celosia::widgets::icon_button(const char* icon, const char* tip, float size) {
    const style::t_look::t_icon_button& look = style::themes::active.icon_button;
    const ImGuiID id = core::id(icon);
    if (size <= 0.f)
        size = core::frame_height();
    const ImRect rect(core::cursor(), core::cursor() + ImVec2(size, size));
    core::layout(rect, IM_TRUNC((size - core::font_size()) * 0.5f));
    bool pressed = false;
    const bool visible = core::add(rect, id);
    accessibility::item(accessibility::e_role::button, tip ? tip : icon);
    if (visible) {
        bool hovered, held;
        pressed = core::button(rect, id, &hovered, &held);
        render_frame_animated(id, rect.Min, rect.Max, look.fill.get(hovered, held && hovered), (float)style::general::rounding);
        render::text::draw_aligned(core::drawlist(), rect.Min, rect.Max, ImVec2(0.5f, 0.5f), look.icon.get(hovered, held), icon, render::text::label_end(icon));
    }
    if (tip)
        tooltip(tip);
    return pressed;
}
