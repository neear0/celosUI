#include "../ui.h"

// where something that's dragged can go, shown over the widgets that take it. see widgets::takes_files() and widgets::takes()

void celosia::render::drop_place(t_id id, const t_rect& rect, const char* text, bool fits, bool over) {
	const t_id key = animations::key("drop_place", id);
	if (!fits && animations::get(key) == 0.f)
		return;
	const style::t_look::t_drop& look = style::themes::active.drop;
	const float shown = animations::set(key, fits ? 1.f : 0.f, look.speed);
	const float there = animations::set(animations::key("dropped_here", id), fits && over ? 1.f : 0.f, look.speed);
	core::t_surface* const surface = core::begin_surface(id, core::t_surface::popup, rect.min, rect.size(), t_vec2());
	surface->shown = true;
	const style::scoped fades(style::opacity, style::opacity * shown);
	const auto between = [there](const style::t_tone& a, const style::t_tone& b) { return t_color(lerp(a.get(), b.get(), there)); };
	const float line = larger(1.f, rounded(look.border_size * style::scale)), rounding = (float)style::general::rounding;
	t_drawlist* const list = core::drawlist();
	list->fill_rect(rect.min, rect.max, between(look.fill, text ? look.fill_over : look.fill_here), rounding);
	list->rect(rect.min, rect.max, between(look.border, look.border_over), rounding, line);
	if (there > 0.f && text) {
		const std::string_view fitting = render::text::fitting(text, rect.width() - line * 6.f);
		const t_vec2 size = render::text::size(fitting.data(), fitting.data() + fitting.size());
		render::text::draw(list, whole(rect.center() - size * 0.5f), style::t_tone(look.text).alpha(there), fitting.data(), fitting.data() + fitting.size());
	}
	core::end_surface();
}

void celosia::render::drop_outline(t_id id, const t_rect& rect) { // of that place once more, over what's dragged and hides it
	const float there = animations::get(animations::key("dropped_here", id));
	if (there == 0.f)
		return;
	const style::t_look::t_drop& look = style::themes::active.drop;
	core::t_surface* const surface = core::begin_surface(hash("##outline", id), core::t_surface::popup, rect.min, rect.size(), t_vec2());
	surface->shown = true;
	core::drawlist()->rect(rect.min, rect.max, style::t_tone(look.border_over).alpha(there), (float)style::general::rounding, larger(1.f, rounded(look.border_size * style::scale)));
	core::end_surface();
}

void celosia::render::drop_line(t_id id, const t_rect& where, bool upright, bool shows) { // between two widgets, what's dropped goes there
	const t_id key = animations::key("drop_line", id);
	if (!shows && animations::get(key) == 0.f)
		return;
	const style::t_look::t_drop& look = style::themes::active.drop;
	const float shown = animations::set(key, shows ? 1.f : 0.f, look.speed), thickness = larger(1.f, rounded(look.border_size * style::scale));
	const t_vec2 size = upright ? t_vec2(thickness, whole(where.height())) : t_vec2(whole(where.width()), thickness), min = floored(where.center() - size * 0.5f);
	const t_rect line(min, min + size);
	core::t_surface* const surface = core::begin_surface(id, core::t_surface::popup, line.min, line.size(), t_vec2());
	surface->shown = true;
	const style::scoped fades(style::opacity, style::opacity * shown);
	core::drawlist()->fill_rect(line.min, line.max, look.border_over, thickness * 0.5f);
	core::end_surface();
}
