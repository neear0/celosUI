#include "../ui.h"

// progress() and spinner(): something is being worked on. both move by ui::time, so they stand still in a test's fixed frame

static float pulse() { return 0.65f + 0.35f * (float)cos(fmod(celosia::ui::time * 0.5, 1.0) * pi * 2.0); } // in place of moving, once in two seconds

void celosia::widgets::progress(const char* label, float amount) {
    const style::t_look::t_progress& look = style::themes::active.progress;
    const t_vec2 inner = style::general::inner_spacing, label_size = render::text::size(label, render::text::label_end(label));
    const t_id id = core::id(label);
    const t_vec2 pos = core::cursor();
    const float line = core::font_size(), height = larger(1.f, rounded(look.height * style::scale)), top = pos.y + whole((line - height) * 0.5f);
    const t_rect bar(pos.x, top, pos.x + core::item_width(label_size.x), top + height);
    const t_vec2 size(bar.width() + (label_size.x > 0.f ? inner.x + label_size.x : 0.f), line);
    core::layout(size, 0.f);
    const bool visible = core::add(t_rect(pos, pos + size), id, core::item_no_focus);
    if (accessibility::active) {
        char percent[16] = "";
        if (amount >= 0.f)
            snprintf(percent, count(percent), "%d%%", (int)(saturate(amount) * 100.f));
        accessibility::item(accessibility::e_role::progress, label, { .value = percent, .amount = saturate(amount) * 100.f, .max = amount < 0.f ? 0.f : 100.f });
    }
    if (!visible)
        return;

    t_drawlist* drawlist = core::drawlist();
    const float rounding = height * 0.5f;
    drawlist->fill_rect(bar.min, bar.max, look.track, rounding);
    float from = 0.f, to;
    float alpha = 1.f;
    if (amount < 0.f && accessibility::less_motion) { // all of it, fading in and out
        alpha = pulse();
        to = 1.f;
    }
    else if (amount < 0.f) { // a third of it, from past the left end to past the right one
        const float at = (float)fmod(ui::time * look.speed, 1.0) * (1.f + 1.f / 3.f);
        from = saturate(at - 1.f / 3.f);
        to = saturate(at);
    }
    else
        to = animations::set(animations::key("progress", id), saturate(amount), style::themes::active.color_speed);
    if (to > from) { // clipped, a bar shorter than it's tall keeps the round end
        const t_vec2 left(bar.min.x + bar.width() * from, bar.min.y), right(bar.min.x + bar.width() * to, bar.max.y);
        drawlist->push_clip(left, right, true);
        const t_vec2 round_left(smaller(left.x, right.x - height), left.y);
        if (!effects::draw(drawlist, round_left, right, style::fills::accent, { rounding, 0.f, 0.f, alpha, look.fill.get() })) {
            t_vec4 color = look.fill.get();
            color.w *= alpha;
            drawlist->fill_rect(round_left, right, t_color(color), rounding);
        }
        drawlist->pop_clip();
    }
    if (label_size.x > 0.f)
        render::text::draw(drawlist, t_vec2(bar.max.x + inner.x, pos.y), look.text, label, render::text::label_end(label));
}

void celosia::render::spinner(t_drawlist* drawlist, t_vec2 center, float across, float alpha) {
    const style::t_look::t_spinner& look = style::themes::active.spinner;
    const float thickness = look.thickness * style::scale, radius = (across - thickness) * 0.5f;
    const auto faded = [&](const style::t_tone& tone, float by) { t_vec4 color = tone.get(); color.w *= by; return t_color(color); };
    drawlist->circle(center, radius, faded(look.track, alpha), thickness);
    if (accessibility::less_motion) {
        drawlist->circle(center, radius, faded(look.arc, pulse() * alpha), thickness);
        return;
    }
    const core::from_left clockwise(center.x - across * 0.5f, center.x + across * 0.5f);
    const float turn = (float)fmod(ui::time * look.speed, 1.0) * pi * 2.f;
    drawlist->path_arc(center, radius, turn, turn + pi * 0.6f);
    drawlist->stroke(faded(look.arc, alpha), thickness);
}

void celosia::widgets::spinner(const char* label, float size) {
    const style::t_look::t_spinner& look = style::themes::active.spinner;
    const t_vec2 inner = style::general::inner_spacing, label_size = render::text::size(label, render::text::label_end(label));
    const float across = size > 0.f ? size : core::font_size(), height = larger(across, label_size.y);
    const t_vec2 pos = core::cursor() + t_vec2(0.f, core::text_offset()), all(across + (label_size.x > 0.f ? inner.x + label_size.x : 0.f), height);
    core::layout(all, 0.f);
    const bool visible = core::add(t_rect(pos, pos + all), core::id(label), core::item_no_focus);
    accessibility::item(accessibility::e_role::progress, label);
    if (!visible)
        return;

    render::spinner(core::drawlist(), t_vec2(pos.x + across * 0.5f, pos.y + height * 0.5f), across);
    if (label_size.x > 0.f)
        render::text::draw(core::drawlist(), t_vec2(pos.x + across + inner.x, pos.y + (height - label_size.y) * 0.5f), look.text, label, render::text::label_end(label));
}
