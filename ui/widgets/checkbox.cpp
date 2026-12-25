#include "../ui.h"

// the box's border in the text color, faint, so an unchecked box shows over the os blur and on both themes. checked, the border
// and the mark ease into the accent, unchecked the mark fades out
static void render_check_mark_animated(t_id id, bool active, bool hovered, bool held, t_drawlist* drawlist, t_rect check_bb, float pad, float square_sz) {
    const celosia::style::t_look::t_checkbox& look = celosia::style::themes::active.checkbox;
    const t_vec4 border = active ? look.border_on.get() : look.border.get(hovered, held).get();
    t_vec4 mark = look.mark.get();
    if (!active)
        mark.w = 0.f;

    const t_color border_animated = celosia::animations::set(celosia::animations::key("checkbox_border", id), border, celosia::style::themes::active.color_speed);
    const t_color mark_animated = celosia::animations::set(celosia::animations::key("checkbox", id), mark, celosia::style::themes::active.color_speed);

    if (!celosia::render::icon(drawlist, celosia::style::themes::active.icons.check, check_bb.GetCenter(), square_sz - pad, mark_animated)) {
        const celosia::core::from_left as_it_is(check_bb.Min.x, check_bb.Max.x);
        celosia::render::check_mark(drawlist, check_bb.Min + t_vec2(pad, pad), square_sz - pad * 2.0f, mark_animated);
    }
    celosia::widgets::render_frame_border_color(check_bb.Min, check_bb.Max, border_animated, (float)celosia::style::general::rounding);
}

bool celosia::widgets::checkbox(const char* label, bool* v) {
    const t_vec2 padding = style::frame::size_padding, inner = style::general::inner_spacing;
    const t_id id = core::id(label);
    const t_vec2 label_size = celosia::render::text::size(label, celosia::render::text::label_end(label));

    const float square_sz = whole(core::font_size() * style::themes::active.checkbox.size); // follows the text size, not the frame padding
    const float row_height = larger(square_sz, label_size.y); // the box and the label are centered on the row
    const t_vec2 pos = core::cursor();
    const t_rect total_bb(pos, pos + t_vec2(square_sz + (label_size.x > 0.0f ? inner.x + label_size.x : 0.0f), row_height + padding.y));
    core::layout(total_bb, padding.y);
    const bool visible = core::add(total_bb, id);
    accessibility::item(accessibility::e_role::checkbox, label, { .state = *v ? accessibility::state_on : 0u });
    if (!visible)
        return false;

    bool hovered, held;
    const bool pressed = core::button(total_bb, id, &hovered, &held);
    if (pressed)
        *v = !*v;

    const t_vec2 check_pos(pos.x, pos.y + whole((row_height - square_sz) * 0.5f));
    const t_rect check_bb(check_pos, check_pos + t_vec2(square_sz, square_sz));

    if (style::drawing::checkbox) {
        t_item box = item(id, label, total_bb, check_bb, hovered, held);
        box.amount = animations::set(animations::key("checkbox_on", id), *v ? 1.f : 0.f, style::themes::active.color_speed);
        style::drawing::checkbox(box);
        return pressed;
    }

    const float pad = larger(1.0f, whole(square_sz / 6.0f));
    render_check_mark_animated(id, *v, hovered, held, core::drawlist(), check_bb, pad, square_sz);

    t_vec2 label_pos = t_vec2(check_bb.Max.x + inner.x, pos.y + whole((row_height - label_size.y) * 0.5f));
    if (label_size.x > 0.0f)
        celosia::render::text::draw(core::drawlist(), label_pos, celosia::style::themes::active.checkbox.text, label, celosia::render::text::label_end(label));

    return pressed;
}

bool celosia::widgets::checkbox_map(const char* label) { return checkbox(label, &celosia::variables::config::bools[label]); }
