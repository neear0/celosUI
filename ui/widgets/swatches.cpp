#include "../ui.h"

// swatches(): a row of round color choices, as tall as a frame, with the label after it. the one col is set to has a ring
// in the text color, hovered ones glow in their own color like color_edit()'s swatch

static bool same_color(const float col[4], t_color color) { // to an 8 bit step
    const t_vec4 c = color.value;
    return fabsf(col[0] - c.x) < 0.5f / 255.f && fabsf(col[1] - c.y) < 0.5f / 255.f && fabsf(col[2] - c.z) < 0.5f / 255.f;
}

static std::array<char, 8> hex(t_color color) { // what it's called
    std::array<char, 8> out;
    const t_rgba rgba = color;
    snprintf(out.data(), out.size(), "#%02X%02X%02X", rgba & 0xFF, (rgba >> 8) & 0xFF, (rgba >> 16) & 0xFF);
    return out;
}

bool celosia::widgets::swatches(const char* label, float col[4], const t_color* colors, int count) {
    if (count <= 0)
        return false;

    const t_id id = core::id(label);
    const t_vec2 label_size = celosia::render::text::size(label, celosia::render::text::label_end(label));
    const float size = core::frame_height();
    const float gap = style::general::inner_spacing.x;
    const t_vec2 pos = core::cursor();
    const float row = size * count + gap * (count - 1);
    const t_rect total(pos, pos + t_vec2(row + (label_size.x > 0.f ? gap + label_size.x : 0.f), size));
    core::layout(total, style::frame::size_padding.y);
    core::add(total, id, core::item_no_focus); // the swatches take the keyboard, also when they don't show
    if (core::measuring())
        return false;
    const core::t_last whole = core::last; // a tooltip after it is about all of it
    accessibility::begin(id, accessibility::e_role::choices, label);
    accessibility::extent(total); // with its label

    t_drawlist* drawlist = core::drawlist();
    const style::t_look::t_swatch& look = style::themes::active.swatch;
    const float scale = celosia::style::scale;
    bool changed = false;
    for (int i = 0; i < count; i++) {
        const t_rect rect(t_vec2(pos.x + (size + gap) * i, pos.y), t_vec2(pos.x + (size + gap) * i + size, pos.y + size));
        const t_id item = hash_of(i, id); // from the row's id, two rows in one window don't share their swatches
        const bool visible = core::add(rect, item);
        if (accessibility::active)
            accessibility::item(accessibility::e_role::choice, hex(colors[i]).data(), { .state = same_color(col, colors[i]) ? accessibility::state_picked : 0u });
        if (!visible)
            continue;
        bool hovered, held;
        if (core::button(rect, item, &hovered, &held) && !same_color(col, colors[i])) {
            col[0] = colors[i].value.x;
            col[1] = colors[i].value.y;
            col[2] = colors[i].value.z;
            col[3] = 1.f;
            changed = true;
        }

        const t_vec4 color = colors[i].value;
        const t_vec2 center = rect.center();
        const float picked = celosia::animations::set(celosia::animations::key("swatch_picked", item), same_color(col, colors[i]) ? 1.f : 0.f, celosia::style::themes::active.color_speed);
        const float glow = celosia::animations::set(celosia::animations::key("swatch_glow", item), hovered ? 1.f : 0.f);
        const float radius = size * 0.5f - look.ring_gap * scale * picked; // shrinks inside the ring once it's picked
        if (glow > 0.01f)
            celosia::effects::glow(drawlist, center - t_vec2(radius, radius), center + t_vec2(radius, radius), t_color(color.x, color.y, color.z, look.glow * glow * style::opacity), radius, look.glow_size * scale);
        drawlist->fill_circle(center, radius, t_color(color.x, color.y, color.z, style::opacity));
        if (picked > 0.01f) {
            t_vec4 ring = look.ring.get();
            ring.w *= picked;
            drawlist->circle(center, size * 0.5f - look.ring_size * 0.5f * scale, t_color(ring), look.ring_size * scale);
        }
    }
    accessibility::end();
    accessibility::drawing(id);
    if (label_size.x > 0.f)
        celosia::render::text::draw(core::drawlist(), t_vec2(pos.x + row + gap, pos.y + (size - label_size.y) * 0.5f), look.text, label, celosia::render::text::label_end(label));

    core::last = whole;
    return changed;
}
