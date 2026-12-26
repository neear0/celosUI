#include "../ui.h"

// cards around whatever is in them. it's measured first, what's behind it has to be drawn before it

static void draw_card(const celosia::layout::t_cell& content, const celosia::style::t_tone& border, bool described) {
    using namespace celosia;
    const style::t_look::t_card& look = style::themes::active.card;
    const float padding = whole(look.padding * style::scale), line = larger(rounded(look.border_size * style::scale), 0.f);
    const t_vec2 pos = whole(core::cursor()), room = core::room(), around(padding, padding);
    const bool fills = core::fill_width(-1.f) >= 0.f;
    const float width = whole(larger(room.x, core::font_size() * 2.f + padding * 2.f)), inside = width - padding * 2.f;
    const float height = core::measuring() ? 0.f : layout::measure_cell(content, inside).y + padding * 2.f;
    const t_rect rect(pos, pos + t_vec2(width, height));
    const core::t_last whole_card{ .rect = rect, .surface = core::surface(), .vertices = core::drawlist()->vertices.size(), .indices = core::drawlist()->indices.size(), .areas = (int)core::surface()->children.size() };
    if (described)
        accessibility::extent(rect);
    if (!core::measuring() && rect.overlaps(core::drawlist()->clip())) {
        core::drawlist()->fill_rect(rect.min, rect.max, look.fill, (float)style::general::rounding);
        if (line > 0.f)
            core::drawlist()->rect(rect.min, rect.max, border, (float)style::general::rounding, line);
    }
    const core::t_cell_before before = core::begin_cell(t_rect(pos + around, pos + t_vec2(padding + inside, larger(room.y - padding, padding))), fills);
    content();
    const t_vec2 size = core::end_cell(before) + around * 2.f;
    core::layout(core::measuring() ? size : t_vec2(width, height), padding);
    if (!core::measuring()) // a tooltip or a menu after it is about all of it
        core::last = whole_card;
}

void celosia::widgets::card(const layout::t_cell& content) {
    const bool described = accessibility::watched; // it has no name, so it's of no use to a screen reader
    if (described)
        accessibility::begin(0, accessibility::e_role::group, nullptr);
    draw_card(content, style::themes::active.card.border, described);
    if (described)
        accessibility::end();
}

int celosia::widgets::ask(const char* label, const char* const answers[], int count, const layout::t_cell* content) {
    const style::t_look::t_ask& look = style::themes::active.ask;
    const t_id id = core::id(label), key = hash("##asked", id);
    struct { int frame = -2; float since = 0.f; } asked;
    asked = core::kept(key, asked);
    if (!core::measuring()) {
        if (asked.frame < core::frame() - 1) {
            asked.since = (float)ui::time;
            accessibility::announce(std::string(label, render::text::label_end(label)).c_str());
        }
        asked.frame = core::frame();
        core::keep(key, asked);
    }
    // a click that was on its way to something else when this came up isn't an answer
    const float left = asked.since + look.wait - (float)ui::time;
    if (left > 0.f)
        ui::animate();

    int picked = -1;
    const auto all = [&] {
        const std::string_view question(label, render::text::label_end(label) - label);
        if (!question.empty()) {
            const style::themes::t_font& bold = style::themes::active.fonts.bold;
            t_typeface* const font = resources::fonts::has(bold.name) ? resources::fonts::get(bold.name, bold.size > 0.f ? bold.size : resources::fonts::size_of(core::font())) : core::font();
            const t_vec2 pos = core::cursor();
            const float width = larger(core::room().x, core::font_size() * 4.f);
            const t_vec2 size = whole(font->measure(label, label + question.size(), 0.f, width) + t_vec2(0.99f, 0.99f));
            core::layout(size + t_vec2(0.f, whole(style::general::spacing.y)), 0.f);
            if (core::add(t_rect(pos, pos + size), 0))
                core::drawlist()->text(pos, look.question, label, label + question.size(), { .font = font, .wrap_width = width });
        }
        if (content) {
            (*content)();
            core::set_cursor(core::cursor() - core::surface()->pos + t_vec2(0.f, (float)core::surface()->scroll + whole(style::general::spacing.y)));
        }

        const widgets::disabled off(left > 0.f);
        const float gap = whole(8.f * style::scale), end = core::cursor().x + core::room().x;
        float x = core::cursor().x;
        for (int i = 0; i < count; i++) {
            const float width = render::text::size(answers[i], render::text::label_end(answers[i])).x + style::frame::size_padding.x * 2.f;
            if (i > 0 && x + gap + width <= end) {
                core::same_line(gap);
                x += gap;
            }
            else
                x = core::cursor().x;
            x += width;
            bool pressed;
            if (i == 0) { // it stands out
                style::t_look::t_button& button = style::themes::active.button;
                const style::scoped fill(button.fill, look.fill), border(button.border, look.fill);
                const style::scoped text(button.text, look.text);
                const style::scoped shader(style::fills::button, style::fills::accent);
                pressed = widgets::button(answers[i], t_vec2(width, 0.f));
            }
            else
                pressed = widgets::button(answers[i], t_vec2(width, 0.f));
            if (pressed)
                picked = i;
        }
    };
    core::push_id(label);
    if (!core::measuring())
        accessibility::begin(id, accessibility::e_role::group, label);
    draw_card(layout::cell(all), look.border, true);
    if (!core::measuring())
        accessibility::end();
    core::pop_id();
    return picked;
}
