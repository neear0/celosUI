#include "../ui.h"

// underline_tabs(): names in a row over a thin line, a thicker one in the accent slides to the picked name

bool celosia::widgets::underline_tabs(const char* label, int* current, const char* const items[], int count) {
    const style::t_look::t_underline_tabs& look = style::themes::active.underline_tabs;
    const ImGuiID id = core::id(label);
    const float gap = IM_TRUNC(look.gap * style::scale), thickness = ImMax(1.f, IM_ROUND(look.thickness * style::scale)), below = IM_TRUNC(style::frame::size_padding.y * 0.6f);
    const float line = core::font_size(), height = line + below * 2.f;
    const ImVec2 pos = core::cursor();
    float width = 0.f;
    for (int i = 0; i < count; i++)
        width += render::text::size(items[i], render::text::label_end(items[i])).x + (i > 0 ? gap : 0.f);
    const ImRect total(pos, pos + ImVec2(ImMax(width, core::room().x), height));
    core::layout(ImVec2(width, height), below);
    const bool visible = core::add(total, id, core::item_no_focus); // the names take the keyboard
    if (core::measuring())
        return false;
    const core::t_last whole = core::last;
    accessibility::begin(id, accessibility::e_role::tabs, label);

    ImDrawList* drawlist = core::drawlist();
    const float hairline = ImMax(1.f, IM_ROUND(style::scale));
    drawlist->AddRectFilled(ImVec2(total.Min.x, total.Max.y - hairline), total.Max, look.track);
    bool changed = false;
    float x = pos.x, picked_x = -1.f, picked_width = 0.f;
    for (int i = 0; i < count; i++) {
        const char* end = render::text::label_end(items[i]);
        const float w = render::text::size(items[i], end).x;
        ImRect rect(x, pos.y, x + w, total.Max.y);
        const ImGuiID item = ImHashData(&i, sizeof(i), id);
        rect.Expand(ImVec2(IM_TRUNC(gap * 0.5f), 0.f)); // the names meet, there's no gap to click into
        const bool shows = core::add(rect, item); // all of them, the keyboard can go to those that don't
        accessibility::item(accessibility::e_role::tab, items[i], { .state = *current == i ? accessibility::state_picked : 0u });
        if (shows) {
            bool hovered, held;
            if (core::button(rect, item, &hovered, &held) && *current != i) {
                *current = i;
                changed = true;
            }
            const ImVec4 color = animations::set(animations::key("underline_tab", item), (*current == i ? look.text_active : look.text.get(hovered, held)).get(), style::themes::active.color_speed);
            render::text::draw(drawlist, ImVec2(x, pos.y + below), ImColor(color), items[i], end);
        }
        if (*current == i) {
            picked_x = x - pos.x;
            picked_width = w;
        }
        x += w + gap;
    }
    accessibility::end();
    if (picked_x >= 0.f && visible) {
        const float left = animations::set(animations::key("underline_x", id), picked_x, look.speed), wide = animations::set(animations::key("underline_width", id), picked_width, look.speed);
        drawlist->AddRectFilled(ImVec2(pos.x + left, total.Max.y - thickness), ImVec2(pos.x + left + wide, total.Max.y), look.line, thickness * 0.5f);
    }
    core::last = whole;
    return changed;
}
