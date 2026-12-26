#include "../ui.h"

static const t_id active_spacing = celosia::animations::key("groupbox_active_spacing");
static const t_id text_color_key = celosia::animations::key("Groupbox Text Color");

// where the groupbox at groupbox::index goes in groupbox::room, moved down by the tab switch animation:
// fullscreen takes all of it, two share the height, four make a 2x2 grid filled row by row
static void rect(celosia::render::groupbox::e_group_layout layout, t_vec2* offset, t_vec2* offset_max, t_vec2* offset_size) {
	using celosia::render::groupbox::e_group_layout;
	const t_vec2 padding = celosia::style::frame::size_padding;
	const t_rect& room = celosia::render::groupbox::room;
	const int columns = layout == e_group_layout::four ? 2 : 1;
	const int rows = layout == e_group_layout::fullscreen ? 1 : 2;
	const int cell = celosia::render::groupbox::index % (columns * rows);
	const float left = room.min.x + padding.x;
	const float width = (room.max.x - padding.x - left) / columns;
	const float height = (room.height() / rows) - padding.y;

	*offset = {
		left + width * (cell % columns),
		room.min.y + celosia::animations::get(active_spacing) + padding.y + (height * (cell / columns))
	};
	*offset_max = {
		offset->x + width - (cell % columns < columns - 1 ? padding.x : 0.f), // a gap between columns, the last one ends at the window's padding
		offset->y + height - padding.y
	};

	*offset_size = {
		offset_max->x - offset->x,
		offset_max->y - offset->y
	};
}

void celosia::render::groupbox::area(const t_rect& new_room) {
	room = new_room;
	index = 0;
}

float celosia::render::groupbox::title_height(const char* description) { // fits the title and description with padding around them, never below style::groupbox::height
	float text = render::text::size("a", nullptr, style::themes::active.fonts.text.get()).y;
	if (description && *description)
		text += render::text::size("a", nullptr, style::themes::active.fonts.small_text.get()).y;
	return larger(style::groupbox::height, text + style::groupbox::padding * 2.f);
}

void celosia::render::groupbox::body(t_drawlist* drawlist, const t_vec2 offset, const t_vec2 offset_max, const char* title, const char* description) {
	const float height = title_height(description);
	const style::t_look::t_groupbox& look = style::themes::active.groupbox;
	const t_color a = look.title_start, b = look.title_end;
	t_color text_color = look.text;

	const bool see_through = style::groupbox::title_style == style::groupbox::minimal && look.title_minimal.get().w < 1.f; // then the panel shows behind all of the title
	render::panel(drawlist, t_vec2(offset.x, offset.y + (see_through ? 0.f : height / 2)), offset_max, look.fill, (float)style::general::rounding);

	switch (style::groupbox::title_style) {
	case style::groupbox::minimal:
		celosia::widgets::add_rect_filled_half_rounded(drawlist, offset, t_vec2(offset_max.x, offset.y + height), look.title_minimal, (float)style::general::rounding);
		effects::gradient(drawlist, t_vec2(offset.x, offset.y + height - 2.f * style::scale), t_vec2(offset_max.x, offset.y + height), a, b); // underline
		break;
	case style::groupbox::full:
		if (!effects::draw(drawlist, offset, t_vec2(offset_max.x, offset.y + height), style::fills::title, { .rounding = (float)style::general::rounding, .color = a }))
			effects::gradient(drawlist, offset, t_vec2(offset_max.x, offset.y + height), a, b, (float)style::general::rounding, 0.f, look.slide); // slowly slides back and forth

		const float text_color_goal = style::themes::text_on(lerp(a.value, b.value, 0.5f * style::themes::active.effects.gradient)).value.x; // against the middle of the bar's gradient

		const float text_color_fl = animations::set(text_color_key, text_color_goal, 1.f);
		text_color = t_color(text_color_fl, text_color_fl, text_color_fl, text_color.value.w);

		break;
	}
	drawlist->rect(offset, offset_max, look.border, (float)style::general::rounding, larger(1.f, rounded(look.border_size * style::scale)));

	t_typeface* font_default = style::themes::active.fonts.text.get();
	t_typeface* font_default_smaller = style::themes::active.fonts.small_text.get();

	const float text_x = offset.x + style::frame::size_padding.x;
	const float center_y = offset.y + height / 2;
	const float title_text_height = render::text::size("a", nullptr, font_default).y;
	const float description_height = render::text::size("a", nullptr, font_default_smaller).y;

	if (description && *description) {
		const float top = center_y - (title_text_height + description_height) / 2; // title and description stacked, centered together
		render::text::draw(drawlist, t_vec2(text_x, top), text_color, title, render::text::label_end(title), font_default);
		render::text::draw(drawlist, t_vec2(text_x, top + title_text_height), text_color, description, nullptr, font_default_smaller);
	}
	else
		render::text::draw(drawlist, t_vec2(text_x, center_y - title_text_height / 2), text_color, title, render::text::label_end(title), font_default);
}

void celosia::render::groupbox::begin(const char* title, const char* description, e_group_layout layout) {
	t_drawlist* drawlist_window = core::drawlist();
	t_vec2 offset, offset_max, offset_size;
	rect(layout, &offset, &offset_max, &offset_size);
	const float height = title_height(description);

	core::push_id(ui::tab_current.c_str()); // the scroll area is per tab, titles can repeat in other tabs without sharing it (its scroll)
	const t_id child = core::id(title);
	core::pop_id();
	accessibility::begin(hash("##groupbox", child), accessibility::e_role::group, title, { .help = description });
	accessibility::extent(t_rect(offset, offset_max));
	body(drawlist_window, offset, offset_max, title, description);
	core::set_cursor(t_vec2(offset.x + style::frame::size_padding.x, offset.y + style::frame::size_padding.y + height));
	scroll_area::begin(child, t_vec2(offset_size.x - style::frame::size_padding.x, offset_size.y - height - (2 * style::frame::size_padding.y)));
	core::surface()->margin = style::frame::size_padding.x; // the same as on the left
	tab_content.children.push_back(core::drawlist());
}

void celosia::render::groupbox::end() {
	index += 1;
	scroll_area::end();
	accessibility::end();
}
