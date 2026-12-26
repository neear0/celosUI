#include "../ui.h"

// combo(): a frame showing the picked item with an arrow, opening a frosted popup under it (above when there's no room
// below) that lists the items, at most max_items rows of them before it scrolls

static float popup_height(int items, float padding) { // of a popup that shows that many items, padding above and below them
    const float spacing = celosia::style::general::spacing.y;
    return (celosia::core::font_size() + spacing) * items - spacing + padding * 2.f;
}

static bool selectable(const char* label, bool selected) { // an item in the popup, as wide as it, highlighted when picked or hovered
    using namespace celosia;
    const t_vec2 spacing = style::general::spacing;
    const t_id id = core::id(label);
    const t_vec2 label_size = render::text::size(label, render::text::label_end(label));
    const t_vec2 pos = core::cursor() + t_vec2(0.f, core::text_offset());
    core::layout(label_size, 0.f);

    // the text stays where it is, the box spans the rest of the line and the spacing around it, the items meet without a gap to click into
    const t_vec2 text_min = pos, text_max(pos.x + larger(label_size.x, core::line_end() - pos.x), pos.y + label_size.y);
    t_rect bb(text_min, text_max);
    const float spacing_left = whole(spacing.x * 0.5f), spacing_up = whole(spacing.y * 0.5f);
    bb.min -= t_vec2(spacing_left, spacing_up);
    bb.max += t_vec2(spacing.x - spacing_left, spacing.y - spacing_up);
    const bool visible = core::add(bb, id);
    accessibility::item(accessibility::e_role::option, label, { .state = selected ? accessibility::state_picked : 0u });
    if (!visible)
        return false;

    bool hovered, held;
    const bool pressed = core::button(bb, id, &hovered, &held);

    const style::t_look::t_combo& look = style::themes::active.combo;
    const t_color col = selected && !hovered && !pressed && !held ? look.row_picked : look.row.get(hovered, pressed || held);
    t_color text = look.text;
    if ((selected && !hovered) || pressed || held) { // on the accent, the theme's text stays unless dark or white is easier to read
        const t_color fill = lerp(style::themes::active.popup.tint.get(), col.value, col.value.w); // as it looks when it's see-through
        const t_color on_accent = celosia::style::themes::text_on(fill);
        if (celosia::style::themes::contrast(on_accent, fill) > celosia::style::themes::contrast(text, fill)) text = on_accent;
    }
    text = t_color(celosia::animations::set(celosia::animations::key("selectable_text", id), t_vec4(text), celosia::style::themes::active.color_speed)); // eases along with the box
    celosia::widgets::render_frame_animated(id, bb.min, bb.max, col);
    celosia::render::text::draw_aligned(core::drawlist(), text_min, text_max, t_vec2(0.f, 0.f), text, label, celosia::render::text::label_end(label), &label_size, &bb);

    if (pressed && core::popup_level() > 0)
        popup::close_current();
    return pressed;
}

bool celosia::widgets::combo(const char* label, int* current, const char* const items[], int count, int max_items) {
    const t_vec2 padding = style::frame::size_padding, inner = style::general::inner_spacing;
    const float rounding = (float)style::general::rounding;
    const t_id id = core::id(label);
    const float arrow_size = core::frame_height();
    const t_vec2 label_size = render::text::size(label, render::text::label_end(label));
    const t_rect frame(core::cursor(), core::cursor() + t_vec2(core::item_width(label_size.x), label_size.y + padding.y * 2.f));
    const t_rect total(frame.min, frame.max + t_vec2(label_size.x > 0.f ? inner.x + label_size.x : 0.f, 0.f));
    core::layout(total, padding.y);
    const t_id popup_id = hash("##ComboPopup", id);
    const bool visible = core::add(total, id);
    const char* const picked_item = *current >= 0 && *current < count ? items[*current] : nullptr;
    accessibility::item(accessibility::e_role::combo, label, { .value = picked_item, .state = accessibility::state_opens | (popup::is_open(popup_id) ? accessibility::state_open : 0u) });
    if (!visible)
        return false;

    bool hovered, held;
    const bool pressed = core::button(frame, id, &hovered, &held);
    bool popup_open = popup::is_open(popup_id);
    if (pressed && !popup_open) {
        popup::open(popup_id);
        popup_open = true;
    }

    // outlined like a button, the outline and the arrow in the accent while it's open
    const style::t_look::t_combo& look = style::themes::active.combo;
    const t_color border = held ? look.border.held : popup_open ? look.border_open : look.border.get(hovered, false);
    const t_color arrow = popup_open ? look.arrow_open : look.arrow;

    if (style::drawing::combo) {
        t_item custom = item(id, label, total, frame, hovered, held);
        custom.amount = animations::set(animations::key("combo_open", id), popup_open ? 1.f : 0.f, style::themes::active.color_speed);
        custom.value = picked_item;
        style::drawing::combo(custom);
    }
    else {
        const float value_x2 = larger(frame.min.x, frame.max.x - arrow_size);
        const float hover = style::fills::frame ? animations::set(animations::key("combo_hover", id), hovered ? 1.f : 0.f, style::themes::active.color_speed) : 0.f;
        if (!effects::draw(core::drawlist(), frame.min, frame.max, style::fills::frame, { rounding, hover, held ? 1.f : 0.f, 1.f, look.fill.get() }))
            core::drawlist()->fill_rect(frame.min, t_vec2(value_x2, frame.max.y), look.fill, rounding, corners::left);
        if (value_x2 + arrow_size - padding.x <= frame.max.x && !render::icon(core::drawlist(), style::themes::active.icons.down, t_vec2(value_x2 + arrow_size * 0.5f, frame.center().y), core::font_size(), arrow))
            render::arrow(core::drawlist(), t_vec2(value_x2 + padding.y, frame.min.y + padding.y) + t_vec2(core::font_size() * 0.5f, core::font_size() * 0.5f), core::font_size() * 0.4f, arrow);
        if (!style::fills::frame.has_edge())
            render_frame_border_animated(id, frame.min, frame.max, border, rounding);

        if (picked_item)
            render::text::draw_aligned(core::drawlist(), frame.min + padding, t_vec2(value_x2, frame.max.y), t_vec2(0.f, 0.f), look.text, picked_item, render::text::label_end(picked_item));
        if (label_size.x > 0.f)
            render::text::draw(core::drawlist(), t_vec2(frame.max.x + inner.x, frame.min.y + padding.y), look.text, label, render::text::label_end(label));
    }

    // at least as wide as the frame, with the items' text lined up with the frame's
    const t_vec2 popup_padding(padding.x, 0.f);
    if (!popup_open || !popup::begin(popup_id, frame, popup_padding, frame.width(), popup_height(max_items > 0 ? max_items : 8, popup_padding.y)))
        return false;

    accessibility::begin(popup_id, accessibility::e_role::list, label, {}, accessibility::place_in_last);
    accessibility::extent(core::surface()->rect());
    bool changed = false;
    for (int i = 0; i < count; i++) {
        core::push_id(i);
        const bool picked = i == *current;
        if (picked)
            core::default_focus(core::id(items[i])); // the keyboard starts at the picked item
        if (selectable(items[i], picked) && !picked) {
            *current = i;
            changed = true;
        }
        core::pop_id();
    }
    accessibility::end();
    popup::end();

    return changed;
}
