#include "../ui.h"

// progress() and spinner(): something is being worked on. both move by ui::time, so they stand still in a test's fixed frame

static float pulse() { return 0.65f + 0.35f * (float)cos(fmod(celosia::ui::time * 0.5, 1.0) * IM_PI * 2.0); } // in place of moving, once in two seconds

void celosia::widgets::progress(const char* label, float amount) {
    const style::t_look::t_progress& look = style::themes::active.progress;
    const ImVec2 inner = style::general::inner_spacing, label_size = render::text::size(label, render::text::label_end(label));
    const ImGuiID id = core::id(label);
    const ImVec2 pos = core::cursor();
    const float line = core::font_size(), height = ImMax(1.f, IM_ROUND(look.height * style::scale)), top = pos.y + IM_TRUNC((line - height) * 0.5f);
    const ImRect bar(pos.x, top, pos.x + core::item_width(label_size.x), top + height);
    const ImVec2 size(bar.GetWidth() + (label_size.x > 0.f ? inner.x + label_size.x : 0.f), line);
    core::layout(size, 0.f);
    const bool visible = core::add(ImRect(pos, pos + size), id, core::item_no_focus);
    if (accessibility::active) {
        char percent[16] = "";
        if (amount >= 0.f)
            ImFormatString(percent, IM_ARRAYSIZE(percent), "%d%%", (int)(ImSaturate(amount) * 100.f));
        accessibility::item(accessibility::e_role::progress, label, { .value = percent, .amount = ImSaturate(amount) * 100.f, .max = amount < 0.f ? 0.f : 100.f });
    }
    if (!visible)
        return;

    ImDrawList* drawlist = core::drawlist();
    const float rounding = height * 0.5f;
    drawlist->AddRectFilled(bar.Min, bar.Max, look.track, rounding);
    float from = 0.f, to;
    float alpha = 1.f;
    if (amount < 0.f && accessibility::less_motion) { // all of it, fading in and out
        alpha = pulse();
        to = 1.f;
    }
    else if (amount < 0.f) { // a third of it, from past the left end to past the right one
        const float at = (float)fmod(ui::time * look.speed, 1.0) * (1.f + 1.f / 3.f);
        from = ImSaturate(at - 1.f / 3.f);
        to = ImSaturate(at);
    }
    else
        to = animations::set(animations::key("progress", id), ImSaturate(amount), style::themes::active.color_speed);
    if (to > from) { // clipped, a bar shorter than it's tall keeps the round end
        const ImVec2 left(bar.Min.x + bar.GetWidth() * from, bar.Min.y), right(bar.Min.x + bar.GetWidth() * to, bar.Max.y);
        drawlist->PushClipRect(left, right, true);
        const ImVec2 round_left(ImMin(left.x, right.x - height), left.y);
        if (!effects::draw(drawlist, round_left, right, style::fills::accent, { rounding, 0.f, 0.f, alpha })) {
            ImVec4 color = look.fill.get();
            color.w *= alpha;
            drawlist->AddRectFilled(round_left, right, ImColor(color), rounding);
        }
        drawlist->PopClipRect();
    }
    if (label_size.x > 0.f)
        render::text::draw(drawlist, ImVec2(bar.Max.x + inner.x, pos.y), look.text, label, render::text::label_end(label));
}

void celosia::widgets::spinner(const char* label, float size) {
    const style::t_look::t_spinner& look = style::themes::active.spinner;
    const ImVec2 inner = style::general::inner_spacing, label_size = render::text::size(label, render::text::label_end(label));
    const float across = size > 0.f ? size : core::font_size(), height = ImMax(across, label_size.y);
    const ImVec2 pos = core::cursor() + ImVec2(0.f, core::text_offset()), all(across + (label_size.x > 0.f ? inner.x + label_size.x : 0.f), height);
    core::layout(all, 0.f);
    const bool visible = core::add(ImRect(pos, pos + all), core::id(label), core::item_no_focus);
    accessibility::item(accessibility::e_role::progress, label);
    if (!visible)
        return;

    ImDrawList* drawlist = core::drawlist();
    const float thickness = look.thickness * style::scale, radius = (across - thickness) * 0.5f;
    const ImVec2 center(pos.x + across * 0.5f, pos.y + height * 0.5f);
    drawlist->AddCircle(center, radius, look.track, 0, thickness);
    if (accessibility::less_motion)
        drawlist->AddCircle(center, radius, look.arc.alpha(pulse()), 0, thickness);
    else {
        const core::from_left clockwise(pos.x, pos.x + across);
        const float turn = (float)fmod(ui::time * look.speed, 1.0) * IM_PI * 2.f;
        drawlist->PathArcTo(center, radius, turn, turn + IM_PI * 0.6f);
        drawlist->PathStroke(look.arc, 0, thickness);
    }
    if (label_size.x > 0.f)
        render::text::draw(drawlist, ImVec2(pos.x + across + inner.x, pos.y + (height - label_size.y) * 0.5f), look.text, label, render::text::label_end(label));
}
