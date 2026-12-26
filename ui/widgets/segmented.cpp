#include "../ui.h"

// segmented(): side by side choices sharing one frame as wide as a slider, with the label after it. a pill in the accent
// slides to the picked one and fades out while nothing is picked (current -1). text over the pill is dark or white,
// whichever stands out more from the accent

bool celosia::widgets::segmented(const char* label, int* current, const char* const items[], int count) {
    if (count <= 0)
        return false;

    const t_vec2 padding = style::frame::size_padding, inner = style::general::inner_spacing;
    const t_id id = core::id(label);
    const t_vec2 label_size = celosia::render::text::size(label, celosia::render::text::label_end(label));
    const t_vec2 pos = core::cursor();
    const t_rect frame(pos, pos + t_vec2(core::item_width(label_size.x), core::frame_height()));
    const t_rect total(pos, frame.max + t_vec2(label_size.x > 0.f ? inner.x + label_size.x : 0.f, 0.f));
    core::layout(total, padding.y);
    const float segment = frame.width() / (float)count;
    const auto rect_of = [&](int i) { return t_rect(t_vec2(frame.min.x + segment * i, frame.min.y), t_vec2(frame.min.x + segment * (i + 1), frame.max.y)); };
    const auto id_of = [&](int i) { return hash_of(i, id); }; // from the control's id, two controls in one window don't share their segments
    const auto add = [&](int i) {
        const bool visible = core::add(rect_of(i), id_of(i));
        accessibility::item(accessibility::e_role::choice, items[i], { .state = *current == i ? accessibility::state_picked : 0u });
        return visible;
    };
    const bool visible = core::add(total, id, core::item_no_focus); // the segments take the keyboard
    const core::t_last whole = core::last; // a tooltip after it is about all of it
    accessibility::begin(id, accessibility::e_role::choices, label);
    accessibility::extent(total); // with its label
    if (!visible && core::reached == 0) { // the keyboard can still go there
        for (int i = 0; i < count; i++)
            add(i);
        accessibility::end();
        core::last = whole;
        return false;
    }

    t_drawlist* drawlist = core::drawlist();
    const style::t_look::t_segmented& look = style::themes::active.segmented;
    const t_vec4 text = look.text.get();
    const float scale = celosia::style::scale;
    const float rounding = (float)style::general::rounding;

    // the frame like a button's: the idle color with an outline a little towards the text color
    if (!celosia::effects::draw(drawlist, frame.min, frame.max, celosia::style::fills::frame, { .rounding = rounding, .color = look.fill.get() }))
        drawlist->fill_rect(frame.min, frame.max, look.fill, rounding);
    if (!celosia::style::fills::frame.has_edge())
        drawlist->rect(frame.min, frame.max, look.border, rounding, celosia::style::frame::border_size);

    bool changed = false;
    for (int i = 0; i < count; i++) {
        const t_rect rect = rect_of(i);
        const t_id item = id_of(i);
        if (!add(i))
            continue;
        bool hovered, held;
        if (core::button(rect, item, &hovered, &held) && *current != i) {
            *current = i;
            changed = true;
        }
        const float hover = celosia::animations::set(celosia::animations::key("segmented_hover", item), hovered && *current != i ? 1.f : 0.f, celosia::style::themes::active.color_speed);
        if (hover > 0.01f) {
            t_vec4 color = look.hover.get();
            color.w *= hover;
            drawlist->fill_rect(rect.min, rect.max, t_color(color), rounding);
        }
    }

    accessibility::end();

    // the pill keeps its place while nothing is picked, so it fades out where it was. a hidden one appears where it's
    // going instead of sliding in from wherever it was last
    const t_id pill_key = celosia::animations::key("segmented_pill", id), alpha_key = celosia::animations::key("segmented_pill_alpha", id);
    const float pill_goal = segment * *current; // from the frame's left edge, so it doesn't trail behind when the groupbox scrolls
    if (*current >= 0 && celosia::animations::get(alpha_key) < 0.01f)
        celosia::animations::snap(pill_key, pill_goal);
    const float pill_x = celosia::animations::set(pill_key, *current >= 0 ? pill_goal : celosia::animations::get(pill_key), look.speed);
    const float pill_alpha = celosia::animations::set(alpha_key, *current >= 0 ? 1.f : 0.f, celosia::style::themes::active.color_speed);
    const float inset = look.pill_gap * scale;
    if (pill_alpha > 0.01f) {
        accessibility::drawing(id_of(*current));
        const t_vec2 pill_min(frame.min.x + pill_x + inset, frame.min.y + inset), pill_max(frame.min.x + pill_x + segment - inset, frame.max.y - inset);
        t_vec4 glow = look.glow.get(), pill = look.pill.get();
        glow.w *= pill_alpha;
        pill.w *= pill_alpha;
        if (!celosia::style::fills::accent.has_edge())
            celosia::effects::glow(drawlist, pill_min, pill_max, t_color(glow), rounding, look.glow_size * scale);
        const float pill_rounding = larger(rounding - inset * 0.5f, 0.f);
        if (!celosia::effects::draw(drawlist, pill_min, pill_max, celosia::style::fills::accent, { pill_rounding, 0.f, 0.f, pill_alpha, look.pill.get() }))
            drawlist->fill_rect(pill_min, pill_max, t_color(pill), pill_rounding);
    }

    const t_vec4 on_accent = look.text_on.get();
    for (int i = 0; i < count; i++) { // each label turns to the text on the accent as far as the pill covers its segment
        const float x = frame.min.x + segment * i;
        const float covered = saturate(1.f - fabsf(pill_x - segment * i) / segment) * pill_alpha;
        const t_vec2 size = celosia::render::text::size(items[i]);
        const t_vec2 at(x + (segment - size.x) * 0.5f, frame.center().y - size.y * 0.5f);
        accessibility::drawing(id_of(i));
        drawlist->push_clip(t_vec2(x, frame.min.y), t_vec2(x + segment, frame.max.y), true);
        celosia::render::text::draw(drawlist, at, t_color(lerp(text, on_accent, covered)), items[i]);
        drawlist->pop_clip();
    }
    accessibility::drawing(id);
    if (label_size.x > 0.f)
        celosia::render::text::draw(core::drawlist(), t_vec2(frame.max.x + inner.x, frame.center().y - label_size.y * 0.5f), look.text, label, celosia::render::text::label_end(label));

    core::last = whole;
    return changed;
}
