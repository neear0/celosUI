#include "../ui.h"

// color_edit(): a swatch that opens a frosted popup with color_picker() in it.
// color_picker(): saturation/value square, hue bar and alpha bar. the gradients are rounded shapes whose vertices get
// their colors from shade(), the gradients are linear so any triangulation of the shape gets them exact

static void shade(t_drawlist* drawlist, int vertex_start, t_vec2 p0, t_vec2 p1, t_vec4 c0, t_vec4 c1) { // the vertices added since vertex_start go from c0 at p0 to c1 at p1, alpha included
    const t_vec2 direction = p1 - p0;
    const float length_sqr = larger(length_squared(direction), 1.f);
    for (int i = vertex_start; i < drawlist->vertices.size(); i++) {
        t_vertex& vertex = drawlist->vertices[i];
        t_vec4 color = lerp(c0, c1, saturate(dot(vertex.pos - p0, direction) / length_sqr));
        color.w *= (float)((vertex.color >> 24) & 0xFF) / 255.f; // keeps the antialiased edge
        vertex.color = packed(color);
    }
}

static void gradient_rect(t_drawlist* drawlist, const t_rect& rect, t_vec2 p0, t_vec2 p1, t_vec4 c0, t_vec4 c1, float rounding, int flags = 0) {
    const int start = drawlist->vertices.size();
    drawlist->fill_rect(rect.min, rect.max, white, rounding, flags);
    shade(drawlist, start, p0, p1, c0, c1);
}

// position is where it's set to, 0 to 1 across the rect. the mouse moves it there while it's held, the arrows step it by a
// hundredth, a tenth with shift. a bar only takes up and down, left and right go on to what's next to it
static bool drag_area(const char* id, const char* name, const t_rect& rect, t_vec2* position, bool bar) {
    using namespace celosia;
    const t_id item = core::id(id);
    const bool visible = core::add(rect, item);
    if (accessibility::active) {
        char value[32];
        if (bar)
            snprintf(value, count(value), "%d%%", (int)((1.f - position->y) * 100.f + 0.5f));
        else
            snprintf(value, count(value), "%d%%, %d%%", (int)(position->x * 100.f + 0.5f), (int)((1.f - position->y) * 100.f + 0.5f));
        accessibility::item(accessibility::e_role::slider, name, { .value = value, .amount = (1.f - position->y) * 100.f, .max = bar ? 100.f : 0.f, .step = 1.f });
    }
    if (!visible)
        return false;
    if (double given; bar && accessibility::given_number(item, &given)) {
        position->y = 1.f - saturate((float)given / 100.f);
        return true;
    }
    bool hovered, held;
    core::button(rect, item, &hovered, &held, core::item_moves);
    if (!held) {
        const auto pressed = [item](int key) { return core::focus_key(item, key) ? 1.f : 0.f; };
        const float step = input::key_down(keys::shift) ? 0.1f : 0.01f;
        const t_vec2 steps(bar ? 0.f : pressed(keys::right) - pressed(keys::left), pressed(keys::down) - pressed(keys::up));
        if (steps.x == 0.f && steps.y == 0.f)
            return false;
        *position = t_vec2(saturate(position->x + steps.x * step), saturate(position->y + steps.y * step));
        return true;
    }
    const t_vec2 mouse = input::mouse_pos();
    *position = t_vec2(saturate((mouse.x - rect.min.x) / rect.width()), saturate((mouse.y - rect.min.y) / rect.height()));
    return true;
}

static void bar_handle(t_drawlist* drawlist, const t_rect& bar, float t) { // across a vertical bar at t (0 top, 1 bottom)
    const float y = lerp(bar.min.y, bar.max.y, t);
    const float scale = celosia::style::scale;
    const t_vec2 top_left(bar.min.x - 2.f * scale, y - 3.f * scale), bottom_right(bar.max.x + 2.f * scale, y + 3.f * scale);
    drawlist->rect(top_left - t_vec2(1, 1), bottom_right + t_vec2(1, 1), rgba(0, 0, 0, 90), 4.f * scale, 1.f);
    drawlist->rect(top_left, bottom_right, white, 3.f * scale, 2.f * scale);
}

bool celosia::widgets::color_picker(const char* label, float col[4], bool alpha, float saturation_min, float value_min) {
    t_drawlist* drawlist = core::drawlist();
    core::push_id(label);

    // grey has no hue and black no saturation either, the last ones picked are kept for as long as the color is the one they made
    float h, s, v;
    to_hsv(col[0], col[1], col[2], h, s, v);
    const t_id id_hue = core::id("##hue_saved"), id_sat = core::id("##sat_saved"), id_color = core::id("##color_saved");
    if (core::kept(id_color, t_rgba(0)) == packed(t_vec4(col[0], col[1], col[2], 1.f))) {
        if (s == 0.f || v == 0.f)
            h = core::kept(id_hue, h);
        if (v == 0.f)
            s = core::kept(id_sat, s);
    }

    const float scale = celosia::style::scale;
    const style::t_look::t_picker& look = style::themes::active.picker;
    const float square = look.square * scale, bar = look.bar * scale, gap = look.gap * scale;
    const t_vec2 pos = core::cursor();
    const t_rect sv_rect(pos, pos + t_vec2(square, square));
    const t_rect hue_rect(t_vec2(sv_rect.max.x + gap, pos.y), t_vec2(sv_rect.max.x + gap + bar, sv_rect.max.y));
    const t_rect alpha_rect(t_vec2(hue_rect.max.x + gap, pos.y), t_vec2(hue_rect.max.x + gap + bar, sv_rect.max.y));
    const t_rect total(pos, alpha ? alpha_rect.max : hue_rect.max);
    core::layout(total);

    const auto sv_position = [&] { // of s and v in the square, 0 to 1
        return t_vec2(saturation_min < 1.f ? saturate((s - saturation_min) / (1.f - saturation_min)) : 0.f, value_min < 1.f ? saturate((1.f - v) / (1.f - value_min)) : 0.f);
    };
    bool changed = false;
    t_vec2 p = sv_position();
    if (drag_area("##sv", accessibility::words.shade, sv_rect, &p, false)) {
        s = lerp(saturation_min, 1.f, p.x);
        v = lerp(1.f, value_min, p.y);
        changed = true;
    }
    p = t_vec2(0.f, h);
    if (drag_area("##hue", accessibility::words.hue, hue_rect, &p, true)) {
        h = smaller(p.y, 0.9999f); // 1 would wrap around to red at the top
        changed = true;
    }
    p = t_vec2(0.f, 1.f - col[3]);
    if (alpha && drag_area("##alpha", accessibility::words.alpha, alpha_rect, &p, true)) {
        col[3] = 1.f - p.y;
        changed = true;
    }
    if (changed) {
        from_hsv(h, s, v, col[0], col[1], col[2]);
        core::keep(id_hue, h);
        core::keep(id_sat, s);
        core::keep(id_color, packed(t_vec4(col[0], col[1], col[2], 1.f)));
    }

    const float rounding = (float)celosia::style::general::rounding;
    t_vec4 hue_color(0, 0, 0, 1);
    from_hsv(h, 1.f, 1.f, hue_color.x, hue_color.y, hue_color.z);
    const t_vec4 opaque(col[0], col[1], col[2], 1.f);

    // saturation left to right, value top to bottom, each from its min. a color is v * lerp(white, hue, s), linear in both,
    // so a white to hue gradient under a black one that gets opaque by 1 - v is exact
    accessibility::drawing(core::id("##sv"));
    const t_vec4 least_saturated = lerp(t_vec4(1, 1, 1, 1), hue_color, saturation_min);
    gradient_rect(drawlist, sv_rect, sv_rect.min, t_vec2(sv_rect.max.x, sv_rect.min.y), least_saturated, hue_color, rounding);
    gradient_rect(drawlist, sv_rect, sv_rect.min, t_vec2(sv_rect.min.x, sv_rect.max.y), t_vec4(0, 0, 0, 0), t_vec4(0, 0, 0, 1.f - value_min), rounding);
    const t_vec2 marker = sv_rect.min + sv_position() * sv_rect.size();
    drawlist->fill_circle(marker, 6.f * scale, packed(opaque));
    drawlist->circle(marker, 7.f * scale, rgba(0, 0, 0, 90), 1.f);
    drawlist->circle(marker, 6.f * scale, white, 2.f * scale);

    // hue, six segments between the primary and secondary colors, the ends rounded
    accessibility::drawing(core::id("##hue"));
    static const t_vec4 hues[7] = { {1,0,0,1}, {1,1,0,1}, {0,1,0,1}, {0,1,1,1}, {0,0,1,1}, {1,0,1,1}, {1,0,0,1} };
    for (int i = 0; i < 6; i++) {
        const t_rect segment(t_vec2(hue_rect.min.x, lerp(hue_rect.min.y, hue_rect.max.y, i / 6.f)), t_vec2(hue_rect.max.x, lerp(hue_rect.min.y, hue_rect.max.y, (i + 1) / 6.f)));
        const int corners = i == 0 ? corners::top : i == 5 ? corners::bottom : corners::none;
        gradient_rect(drawlist, segment, segment.min, t_vec2(segment.min.x, segment.max.y), hues[i], hues[i + 1], rounding, corners);
    }
    bar_handle(drawlist, hue_rect, h);

    if (alpha) { // opaque at the top, see-through at the bottom, over a checkerboard
        accessibility::drawing(core::id("##alpha"));
        render::checkered(drawlist, alpha_rect, rgba(0, 0, 0, 0), bar / 2.f, rounding);
        gradient_rect(drawlist, alpha_rect, alpha_rect.min, t_vec2(alpha_rect.min.x, alpha_rect.max.y), opaque, t_vec4(opaque.x, opaque.y, opaque.z, 0.f), rounding);
        bar_handle(drawlist, alpha_rect, 1.f - col[3]);
    }

    core::pop_id();
    return changed;
}

static std::array<char, 16> hex(const float col[4], bool alpha) {
    std::array<char, 16> out;
    const t_rgba rgba = packed(t_vec4(col[0], col[1], col[2], col[3]));
    if (alpha)
        snprintf(out.data(), out.size(), "#%02X%02X%02X%02X", rgba & 0xFF, (rgba >> 8) & 0xFF, (rgba >> 16) & 0xFF, rgba >> 24);
    else
        snprintf(out.data(), out.size(), "#%02X%02X%02X", rgba & 0xFF, (rgba >> 8) & 0xFF, (rgba >> 16) & 0xFF);
    return out;
}

bool celosia::widgets::color_edit(const char* label, float col[4], bool alpha, float saturation_min, float value_min) {
    const t_vec2 padding = style::frame::size_padding, inner = style::general::inner_spacing;
    const float rounding = (float)style::general::rounding;
    const t_id id = core::id(label);
    const t_vec2 label_size = celosia::render::text::size(label, celosia::render::text::label_end(label));
    const float size = core::frame_height();
    const t_vec2 pos = core::cursor();
    const t_rect swatch(pos, pos + t_vec2(size, size));
    const t_rect total(pos, pos + t_vec2(size + (label_size.x > 0.f ? inner.x + label_size.x : 0.f), size));
    core::layout(total, padding.y);
    core::push_id(label);
    const t_id popup_id = core::id("##picker");
    core::pop_id();
    const bool visible = core::add(total, id);
    if (accessibility::active)
        accessibility::item(accessibility::e_role::color, label, { .value = hex(col, alpha).data(), .state = accessibility::state_opens | (popup::is_open(popup_id) ? accessibility::state_open : 0u) });
    if (!visible)
        return false;

    bool hovered, held;
    const bool pressed = core::button(total, id, &hovered, &held);

    const style::t_look::t_swatch& look = style::themes::active.swatch;
    const t_vec4 color(col[0], col[1], col[2], (alpha ? col[3] : 1.f) * style::opacity);
    const float glow = celosia::animations::set(celosia::animations::key("color_edit_glow", id), hovered ? 1.f : 0.f);
    if (glow > 0.01f) // glows in its own color while hovered
        celosia::effects::glow(core::drawlist(), swatch.min, swatch.max, t_color(color.x, color.y, color.z, look.glow * glow * style::opacity), rounding, look.glow_size * celosia::style::scale);
    render::checkered(core::drawlist(), swatch, packed(color), size / 4.f, rounding);
    core::drawlist()->rect(swatch.min, swatch.max, rgba(255, 255, 255, (int)((40 + 60 * glow) * style::opacity)), rounding);
    if (label_size.x > 0.f)
        celosia::render::text::draw(core::drawlist(), t_vec2(swatch.max.x + inner.x, pos.y + (size - label_size.y) * 0.5f), look.text, label, celosia::render::text::label_end(label));

    core::push_id(label);
    if (pressed)
        popup::open(popup_id);

    bool changed = false;
    const t_rect anchor(swatch.min, swatch.max + t_vec2(0.f, style::general::spacing.y + 4.f * celosia::style::scale)); // a little gap under the swatch
    if (popup::begin(popup_id, anchor, celosia::style::general::padding)) {
        accessibility::begin(popup_id, accessibility::e_role::group, label, {}, accessibility::place_in_last);
        accessibility::extent(core::surface()->rect());
        changed = color_picker("##body", col, alpha, saturation_min, value_min);
        widgets::text(hex(col, alpha).data());
        accessibility::end();
        popup::end();
    }
    core::pop_id();
    return changed;
}
