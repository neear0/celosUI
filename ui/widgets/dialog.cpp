#include "../ui.h"

// dialogs are popups in the middle that a click elsewhere doesn't close, with the rest of the window darkened

static struct { t_id id = 0; bool keyboard = false; } asked; // open(), until begin() comes by

static t_id dialog_id(const char* title) { return hash(title, hash("##dialog")); }

void celosia::dialog::open(const char* title) { asked = { dialog_id(title), core::pressed_by_keyboard() }; }

bool celosia::dialog::begin(const char* title, float width) {
    const t_id id = dialog_id(title), dim_id = hash("##behind", id);
    if (asked.id == id && !core::measuring()) {
        core::open_popup(id, asked.keyboard, true);
        asked = {};
        animations::snap(dim_id, 0.f);
    }
    if (!core::popup_open(id))
        return false;

    const t_rect window = core::window_rect();
    core::t_surface* behind = core::begin_surface(dim_id, core::t_surface::popup, window.min, window.size(), t_vec2(0.f, 0.f));
    behind->shown = true;
    t_vec4 color = style::themes::active.dialog.behind.get();
    color.w *= animations::set(dim_id, 1.f, style::themes::active.color_speed);
    behind->drawlist.fill_rect(window.min, window.max, t_color(color), style::window::rounding());
    core::end_surface();

    const t_vec2 padding = style::frame::size_padding * 2.f;
    if (!popup::begin_centered(id, padding, whole(smaller(width * style::scale, ui::display_size.x - padding.x * 2.f))))
        return false;
    accessibility::begin(id, accessibility::e_role::dialog, title, {}, accessibility::place_on_top);
    accessibility::extent(core::surface()->rect());
    t_typeface* font = style::themes::active.fonts.title.get();
    const char* end = render::text::label_end(title);
    const t_vec2 pos = core::cursor(), size = render::text::size(title, end, font);
    core::layout(size + t_vec2(0.f, whole(padding.y * 0.25f)), 0.f);
    render::text::draw(core::drawlist(), pos, style::themes::active.dialog.title, title, end, font);
    return true;
}

void celosia::dialog::close() { popup::close_current(); }
void celosia::dialog::end() {
    accessibility::end();
    popup::end();
}

bool celosia::dialog::confirm(const char* title, const char* text, const char* yes, const char* no) {
    if (!begin(title))
        return false;
    widgets::paragraph(text);
    const t_vec2 padding = style::frame::size_padding;
    const float gap = whole(8.f * style::scale);
    const auto width = [&](const char* label) { return render::text::size(label, render::text::label_end(label)).x + padding.x * 2.f; };
    const core::t_surface* surface = core::surface(); // the buttons are on the right
    const float x = surface->size.x - surface->padding.x - width(no) - gap - width(yes);
    core::set_cursor(t_vec2(larger(x, surface->padding.x), core::cursor().y - surface->pos.y + (float)surface->scroll + padding.y));
    const bool cancelled = widgets::button(no);
    core::same_line(gap);
    core::default_focus(core::id(no));
    const bool confirmed = widgets::button(yes);
    if (cancelled || confirmed)
        close();
    end();
    return confirmed;
}

static const celosia::ui::t_kept kept(asked);
