#include "pages.h"

// what the pages change values with, all of them look and work the same: a row with what a value is called, what changes it and
// an arrow that puts it back

using namespace celosia;
using style::t_tone;

float celosia::tools::scale_end(float value) {
    const float below = powf(10.f, floorf(log10f(value)));
    for (const float step : { 1.f, 1.5f, 2.f, 3.f, 4.f, 5.f, 6.f, 8.f })
        if (value <= below * step * 1.0001f)
            return below * step;
    return below * 10.f;
}

int celosia::tools::digits_for(float most) { return most > 50.f ? 0 : most > 5.f ? 1 : most > 0.5f ? 2 : 3; }

std::string celosia::tools::hex(const t_vec4& color, bool alpha) {
    const t_rgba c = packed(color);
    char text[16];
    snprintf(text, sizeof(text), alpha ? "#%02X%02X%02X%02X" : "#%02X%02X%02X", c & 0xFF, c >> 8 & 0xFF, c >> 16 & 0xFF, c >> 24);
    return text;
}

bool celosia::tools::value_name(std::string_view text, const char* about, const char* where) {
    t_rect rect(core::cursor(), core::cursor() + t_vec2(core::room().x, core::frame_height()));
    float hovered = 0.f;
    bool visible, held = false;
    if (where) {
        const widgets::t_custom w = widgets::custom("##name", { .label = false });
        accessibility::name(where);
        held = w.id && core::active() == w.id;
        rect = w.frame, hovered = w.hovered, visible = w.visible;
    }
    else {
        core::layout(rect, style::frame::size_padding.y);
        visible = core::add(rect, 0);
    }
    if (about && *about)
        widgets::tooltip(about);
    if (visible) {
        const std::string_view fits = render::text::fitting(text, rect.width(), nullptr, true);
        const t_vec2 pos(rect.min.x, whole(rect.center().y - core::font_size() * 0.5f));
        render::text::draw(core::drawlist(), pos, t_tone(style::tones::text).alpha(lerp(0.8f, 1.f, hovered)), fits.data(), fits.data() + fits.size());
    }
    return held;
}

bool celosia::tools::put_back(const std::string& name, bool other, const char* was) {
    const float size = 20.f;
    if (!other) {
        core::layout(t_vec2(rounded(size * style::scale), core::frame_height()));
        return false;
    }
    const widgets::t_custom w = widgets::custom("##back", { .size = { size, 0.f }, .label = false });
    accessibility::name(("Put " + name + " back").c_str());
    if (w.visible) { // an arrow that goes back
        const t_vec2 center = w.frame.center();
        const float radius = 5.f * style::scale, thick = 1.5f * style::scale, begin = pi * -0.75f, tip = 3.5f * style::scale;
        const t_rgba color = t_tone(style::tones::accent).mix(style::tones::text, w.hovered);
        w.drawlist->path_arc(center, radius, begin, pi * 0.75f);
        w.drawlist->stroke(color, thick);
        const t_vec2 end = center + t_vec2(cosf(begin), sinf(begin)) * radius;
        w.drawlist->fill_triangle(end + t_vec2(-tip, tip), end + t_vec2(-tip, -tip), end + t_vec2(tip, tip), color);
    }
    widgets::tooltip((std::string("It was ") + was).c_str());
    return w.pressed;
}

bool celosia::tools::value_slider(const std::string& name, float* value, float from, float to, int digits, float least) {
    bool changed = false;
    layout::row({ layout::grow(), layout::fixed(64.f) },
        [&] {
            float moved = *value;
            if (widgets::slider_float("##slider", &moved, smaller(from, moved), larger(to, moved), "")) {
                *value = strtof(number(moved, digits).c_str(), nullptr);
                changed = true;
            }
            accessibility::name(name.c_str());
        },
        [&] {
            changed |= widgets::number("##number", value, least, FLT_MAX, powf(10.f, (float)-digits));
            accessibility::name(name.c_str());
        });
    return changed;
}

bool celosia::tools::begin_color(const std::string& name, const std::string& value, const t_vec4& color) {
    const t_id popup_id = core::id("##colors");
    const float size = core::frame_height();
    const widgets::t_custom w = widgets::custom("##color", { .size = { size / style::scale, 0.f }, .role = accessibility::e_role::color,
        .about = { .value = value.c_str(), .state = accessibility::state_opens | (popup::is_open(popup_id) ? accessibility::state_open : 0u) }, .label = false });
    accessibility::name(("Pick " + name).c_str());
    if (w.visible) {
        const float rounding = (float)style::general::rounding;
        render::checkered(w.drawlist, w.frame, packed(color), whole(size * 0.25f), rounding);
        w.drawlist->rect(w.frame.min, w.frame.max, t_tone(style::tones::text).alpha(0.2f + 0.4f * w.hovered), rounding);
    }
    if (w.pressed)
        popup::open(popup_id);
    return popup::begin(popup_id, w.frame, style::general::padding);
}

int celosia::tools::theme_colors(std::span<const t_swatch> colors, int picked) {
    int out = -1;
    for (int i = 0; i < (int)colors.size(); i++) {
        if (i % 6 > 0)
            core::same_line(whole(7.f * style::scale));
        const widgets::t_custom w = widgets::custom(colors[i].name, { .size = { 28.f, 28.f }, .role = accessibility::e_role::choice, .about = { .state = i == picked ? accessibility::state_picked : 0u }, .label = false });
        if (w.visible) {
            const float rounding = (float)style::general::rounding;
            render::checkered(w.drawlist, w.frame, packed(colors[i].color), whole(w.frame.width() * 0.25f), rounding);
            w.drawlist->rect(w.frame.min, w.frame.max, t_tone(style::tones::text).alpha(i == picked ? 1.f : 0.2f + 0.4f * w.hovered), rounding, i == picked ? 2.f * style::scale : 1.f);
        }
        widgets::tooltip(colors[i].name);
        if (w.pressed)
            out = i;
    }
    space(2.f);
    return out;
}
