#include "../ui.h"

// text(): a line of text as an item, in the current font and the theme's text color

void celosia::widgets::text(const char* text) {
    const t_vec2 pos = core::cursor() + t_vec2(0.f, core::text_offset()); // lined up with the text before it on the line
    const t_vec2 size = celosia::render::text::size(text);
    core::layout(size, 0.f);
    const bool visible = core::add(t_rect(pos, pos + size), 0);
    accessibility::item(accessibility::e_role::text, text);
    if (!visible)
        return;
    celosia::render::text::draw(core::drawlist(), pos, celosia::style::t_tone(celosia::style::tones::text), text);
}

void celosia::widgets::paragraph(const char* text) {
    const t_vec2 pos = core::cursor();
    const float width = larger(core::room().x, core::font_size() * 4.f);
    const t_vec2 size = whole(core::font()->CalcTextSizeA(core::font_size(), FLT_MAX, width, text) + t_vec2(0.99f, 0.99f));
    core::layout(size, 0.f);
    const bool visible = core::add(t_rect(pos, pos + size), 0);
    accessibility::item(accessibility::e_role::text, text);
    if (visible)
        core::drawlist()->text(pos, celosia::style::t_tone(celosia::style::tones::text), text, nullptr, { .wrap_width = width });
}
