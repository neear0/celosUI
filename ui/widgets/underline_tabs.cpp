#include "../ui.h"

// underline_tabs(): names in a row over a thin line, a thicker one in the accent slides to the picked name

bool celosia::widgets::underline_tabs(const char* label, int* current, const char* const items[], int count) {
    const style::t_look::t_underline_tabs& look = style::themes::active.underline_tabs;
    const t_id id = core::id(label);
    const float gap = whole(look.gap * style::scale), thickness = larger(1.f, rounded(look.thickness * style::scale)), below = whole(style::frame::size_padding.y * 0.6f);
    const float line = core::font_size(), height = line + below * 2.f;
    const t_vec2 pos = core::cursor();
    float width = 0.f;
    for (int i = 0; i < count; i++)
        width += render::text::size(items[i], render::text::label_end(items[i])).x + (i > 0 ? gap : 0.f);
    const t_rect total(pos, pos + t_vec2(larger(width, core::room().x), height));
    core::layout(t_vec2(width, height), below);
    const bool visible = core::add(total, id, core::item_no_focus); // the names take the keyboard
    if (core::measuring())
        return false;
    const core::t_last tabs = core::last;
    accessibility::begin(id, accessibility::e_role::tabs, label);
    accessibility::extent(total); // the line goes on after them

    t_drawlist* drawlist = core::drawlist();
    const float hairline = larger(1.f, rounded(style::scale));
    drawlist->fill_rect(t_vec2(total.min.x, total.max.y - hairline), total.max, look.track);
    bool changed = false;
    float x = pos.x, picked_x = -1.f, picked_width = 0.f;
    for (int i = 0; i < count; i++) {
        const char* end = render::text::label_end(items[i]);
        const float w = render::text::size(items[i], end).x;
        t_rect rect(x, pos.y, x + w, total.max.y);
        const t_id item = hash_of(i, id);
        rect.expand(t_vec2(whole(gap * 0.5f), 0.f)); // the names meet, there's no gap to click into
        const bool shows = core::add(rect, item); // all of them, the keyboard can go to those that don't
        accessibility::item(accessibility::e_role::tab, items[i], { .state = *current == i ? accessibility::state_picked : 0u });
        if (shows) {
            bool hovered, held;
            if (core::button(rect, item, &hovered, &held) && *current != i) {
                *current = i;
                changed = true;
            }
            const t_vec4 color = animations::set(animations::key("underline_tab", item), (*current == i ? look.text_active : look.text.get(hovered, held)).get(), style::themes::active.color_speed);
            render::text::draw(drawlist, t_vec2(x, pos.y + below), t_color(color), items[i], end);
        }
        if (*current == i) {
            picked_x = x - pos.x;
            picked_width = w;
        }
        x += w + gap;
    }
    accessibility::end();
    if (picked_x >= 0.f && visible) {
        accessibility::drawing(hash_of(*current, id));
        const float left = animations::set(animations::key("underline_x", id), picked_x, look.speed), wide = animations::set(animations::key("underline_width", id), picked_width, look.speed);
        drawlist->fill_rect(t_vec2(pos.x + left, total.max.y - thickness), t_vec2(pos.x + left + wide, total.max.y), look.line, thickness * 0.5f);
    }
    core::last = tabs;
    return changed;
}
