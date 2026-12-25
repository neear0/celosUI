#include "../ui.h"

// a row that opens and closes what's under it. how far open it is eases, what's in it is cut off there meanwhile

static struct { t_id id = 0; int settled = -1; } opened; // the one a click just opened, what comes out of it is scrolled into view. settled: the frame it was all there

static float amount_open(t_id id, bool open) { // once a frame, what's measured has to come out the way it's drawn
    using namespace celosia;
    const t_id key = animations::key("open", id), at = animations::key("open_at", id);
    if (core::kept(at, -1) == core::frame())
        return animations::get(key);
    core::keep(at, core::frame());
    return animations::set(key, open ? 1.f : 0.f, style::themes::active.fold.speed);
}

static void arrow(t_drawlist* drawlist, t_vec2 center, float radius, t_rgba color, float open) { // to the right, and down once it's open
    const celosia::style::themes::t_icons& icons = celosia::style::themes::active.icons;
    if (celosia::render::icon(drawlist, open > 0.5f ? icons.down : icons.right, center, radius * 2.5f, color, open <= 0.5f))
        return;
    const float cos = cosf(open * pi * 0.5f), sin = sinf(open * pi * 0.5f);
    const auto turned = [&](float x, float y) { return center + t_vec2(x * cos - y * sin, x * sin + y * cos) * radius; };
    drawlist->fill_triangle(turned(0.75f, 0.f), turned(-0.75f, 0.866f), turned(-0.75f, -0.866f), color);
}

bool celosia::widgets::fold(const char* label, const t_fold_options& options, const layout::t_cell* content) {
    const style::t_look::t_fold& look = style::themes::active.fold;
    const t_id id = core::id(label), remembered = animations::key("is_open", id);
    bool open = content && (options.is_open ? *options.is_open : core::kept(remembered, options.open));
    const float amount = content ? amount_open(id, open) : 0.f;

    // the row: what state it's in, what it's called, more about it, and at its end a value and the arrow
    const float line = core::font_size(), side = whole(style::frame::size_padding.x * 0.6f), above = whole(style::frame::size_padding.y * 0.6f), gap = whole(line * 0.6f);
    const std::string_view name(label, render::text::label_end(label) - label), about = options.about ? options.about : "", value = options.value ? options.value : "";
    const auto width_of = [](std::string_view text) { return render::text::size(text.data(), text.data() + text.size()).x; };
    const bool marked = options.state != fold_plain || options.icon;
    const float indent = side + (marked ? line + gap : 0.f), value_width = value.empty() ? 0.f : gap + width_of(value), arrow_width = content || !value.empty() ? gap + line * 0.6f : 0.f; // the values of rows under each other line up, also of one that doesn't open
    const t_vec2 pos = whole(core::cursor());
    const float natural = indent + width_of(name) + (about.empty() ? 0.f : gap + width_of(about.substr(0, about.find('\n')))) + value_width + arrow_width + side;
    float width = core::measuring() ? smaller(natural, core::room().x) : whole(larger(core::room().x, line * 4.f));
    const t_rect row(pos, pos + t_vec2(width, line + above * 2.f));

    const bool visible = core::add(row, content ? id : 0);
    if (accessibility::active && !core::measuring()) {
        static std::string more;
        more = content ? "" : std::string(name);
        const char* const said = options.state == fold_busy ? accessibility::words.busy : options.state == fold_done ? accessibility::words.done : options.state == fold_failed ? accessibility::words.failed : "";
        for (const std::string_view part : { about, value, std::string_view(said) })
            if (!part.empty())
                (more += more.empty() ? "" : ", ") += part;
        if (content)
            accessibility::item(accessibility::e_role::button, label, { .help = more.c_str(), .state = accessibility::state_opens | (open ? accessibility::state_open : 0u) });
        else {
            accessibility::item(accessibility::e_role::text, "");
            accessibility::name(more.c_str());
        }
    }
    const core::t_last header = core::last;
    bool pressed = false;
    if (visible) {
        bool hovered = false, held = false;
        t_drawlist* const drawlist = core::drawlist();
        if (content) {
            pressed = core::button(row, id, &hovered, &held);
            render_frame_animated(id, row.min, row.max, look.fill.get(hovered, held), (float)style::general::rounding);
        }
        const float top = row.min.y + above, middle = top + line * 0.5f;
        if (content)
            arrow(drawlist, t_vec2(row.max.x - side - line * 0.3f, middle), line * 0.32f, look.arrow, amount);
        float right = row.max.x - side - arrow_width;
        if (!value.empty()) {
            render::text::draw(drawlist, t_vec2(right - width_of(value), top), look.about, value.data(), value.data() + value.size());
            right -= value_width;
        }
        if (marked) { // the spinner gives way to what came of it
            const float busy = animations::set(animations::key("busy", id), options.state == fold_busy ? 1.f : 0.f, style::themes::active.color_speed);
            const t_vec2 center(row.min.x + side + line * 0.5f, middle);
            if (busy > 0.01f)
                render::spinner(drawlist, center, line, busy);
            t_vec4 color = (options.state == fold_failed ? look.failed : options.icon ? look.about : look.done).get();
            color.w *= 1.f - busy;
            const style::themes::t_icons& icons = style::themes::active.icons;
            if (busy > 0.99f)
                ;
            else if (options.state == fold_failed) {
                if (!render::icon(drawlist, icons.close, center, line, t_color(color)))
                    render::cross(drawlist, center, line * 0.6f, t_color(color));
            }
            else if (options.icon) {
                const t_vec2 room = render::text::size(options.icon);
                render::text::draw(drawlist, center - room * 0.5f, t_color(color), options.icon);
            }
            else if (!render::icon(drawlist, icons.check, center, line, t_color(color))) {
                const core::from_left as_it_is(center.x - line * 0.5f, center.x + line * 0.5f);
                render::check_mark(drawlist, center - t_vec2(line, line) * 0.35f, line * 0.7f, t_color(color));
            }
        }
        float x = row.min.x + indent;
        for (const bool first : { true, false }) { // what's called what comes first, more about it gets what's left
            const std::string_view text = render::text::fitting(first ? name : about, right - x);
            if (!text.empty())
                render::text::draw(drawlist, t_vec2(x, top), first ? look.text : look.about, text.data(), text.data() + text.size());
            x += width_of(text) + gap;
        }
    }
    if (content && core::focus_key(id, open ? keys::left : keys::right))
        pressed = true;
    if (pressed) {
        open = !open;
        if (options.is_open)
            *options.is_open = open;
        else
            core::keep(remembered, open);
        opened = open ? decltype(opened){ id } : decltype(opened){};
        ui::animate();
    }

    // and what's under it
    float height = row.height();
    if (amount > 0.f) {
        core::push_id(label);
        core::t_surface* const surface = core::surface();
        const float space = whole(style::general::spacing.y);
        const t_vec2 from(row.min.x + indent, row.max.y + space);
        const t_rect cell(from, t_vec2(larger(row.min.x + core::room().x, from.x + line), from.y + core::room().y));
        const bool fills = core::fill_width(-1.f) >= 0.f, moving = amount < 1.f;
        const t_rect clip = surface->clip;
        float shown = 0.f;
        if (moving) { // cut off there, and what's out of the window doesn't count or a long one would be open at once
            shown = whole(smaller(layout::measure_cell(*content, cell.width()).y + space, ui::display_size.y) * amount);
            t_rect part(clip.min.x, row.max.y, clip.max.x, from.y + shown);
            part.clip_inside(clip);
            surface->clip = part;
            core::drawlist()->push_clip(part.min, part.max, false);
        }
        const core::t_cell_before before = core::begin_cell(cell, fills);
        (*content)();
        const t_vec2 size = core::end_cell(before);
        if (moving) {
            core::drawlist()->pop_clip();
            surface->clip = clip;
        }
        else
            shown = size.y + space;
        height += space + shown;
        if (core::measuring())
            width = larger(width, indent + size.x);
        core::pop_id();
        core::last = header; // a tooltip after it is about the row
    }
    core::layout(t_vec2(width, height), above);

    if (opened.id == id && open && !core::measuring() && !core::trial) { // all of what came out of it, or as much as there's room for with the row over it
        const core::t_surface* const surface = core::surface();
        const float room = surface->inner.height() - (style::general::spacing.y + 3.f * style::scale) * 2.f;
        core::show(surface->id, t_rect(row.min, t_vec2(row.max.x, row.min.y + clamp(height, row.height(), larger(room, row.height())))));
        if (amount >= 1.f && opened.settled >= 0 && core::frame() > opened.settled)
            opened = {};
        else {
            if (amount >= 1.f && opened.settled < 0)
                opened.settled = core::frame();
            ui::animate(); // how far it can be scrolled is only known in the next one
        }
    }
    return pressed;
}

static const celosia::ui::t_kept kept(opened);
