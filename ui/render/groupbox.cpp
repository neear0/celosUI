#include "../ui.h"

static const ImGuiID active_spacing = celosia::animations::key("groupbox_active_spacing");
static const ImGuiID text_color_key = celosia::animations::key("Groupbox Text Color");

// where the groupbox at groupbox::index goes in groupbox::room, moved down by the tab switch animation:
// fullscreen takes all of it, two share the height, four make a 2x2 grid filled row by row
static void rect(celosia::render::groupbox::e_group_layout layout, ImVec2* offset, ImVec2* offset_max, ImVec2* offset_size) {
	using celosia::render::groupbox::e_group_layout;
	const ImVec2 padding = celosia::style::frame::size_padding;
	const ImRect& room = celosia::render::groupbox::room;
	const int columns = layout == e_group_layout::four ? 2 : 1;
	const int rows = layout == e_group_layout::fullscreen ? 1 : 2;
	const int cell = celosia::render::groupbox::index % (columns * rows);
	const float left = room.Min.x + padding.x;
	const float width = (room.Max.x - padding.x - left) / columns;
	const float height = (room.GetHeight() / rows) - padding.y;

	*offset = {
		left + width * (cell % columns),
		room.Min.y + celosia::animations::get(active_spacing) + padding.y + (height * (cell / columns))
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

void celosia::render::groupbox::area(const ImRect& new_room) {
	room = new_room;
	index = 0;
}

float celosia::render::groupbox::title_height(const char* description) { // fits the title and description with padding around them, never below style::groupbox::height
	float text = render::text::size("a", nullptr, style::themes::active.fonts.text.get()).y;
	if (description && *description)
		text += render::text::size("a", nullptr, style::themes::active.fonts.small_text.get()).y;
	return ImMax(style::groupbox::height, text + style::groupbox::padding * 2.f);
}

void celosia::render::groupbox::body(ImDrawList* drawlist, const ImVec2 offset, const ImVec2 offset_max, const char* title, const char* description) {
	const float height = title_height(description);
	const style::t_look::t_groupbox& look = style::themes::active.groupbox;
	const ImColor a = look.title_start, b = look.title_end;
	ImColor text_color = look.text;

	render::panel(drawlist, ImVec2(offset.x, offset.y + height / 2), offset_max, look.fill, (float)style::general::rounding);

	switch (style::groupbox::title_style) {
	case style::groupbox::minimal:
		celosia::widgets::add_rect_filled_half_rounded(drawlist, offset, ImVec2(offset_max.x, offset.y + height), look.title_minimal, (float)style::general::rounding);
		effects::gradient(drawlist, ImVec2(offset.x, offset.y + height - 2.f * style::scale), ImVec2(offset_max.x, offset.y + height), a, b); // underline
		break;
	case style::groupbox::full:
		if (!effects::draw(drawlist, offset, ImVec2(offset_max.x, offset.y + height), style::fills::title, { (float)style::general::rounding }))
			effects::gradient(drawlist, offset, ImVec2(offset_max.x, offset.y + height), a, b, (float)style::general::rounding, 0.f, look.slide); // slowly slides back and forth

		const float text_color_goal = style::themes::text_on(ImLerp(a.Value, b.Value, 0.5f * style::themes::active.effects.gradient)).Value.x; // against the middle of the bar's gradient

		const float text_color_fl = animations::set(text_color_key, text_color_goal, 1.f);
		text_color = ImColor(text_color_fl, text_color_fl, text_color_fl, text_color.Value.w);

		break;
	}
	drawlist->AddRect(offset, offset_max, look.border, (float)style::general::rounding, 0, ImMax(1.f, IM_ROUND(look.border_size * style::scale)));

	ImFont* font_default = style::themes::active.fonts.text.get();
	ImFont* font_default_smaller = style::themes::active.fonts.small_text.get();

	const float text_x = offset.x + style::frame::size_padding.x;
	const float center_y = offset.y + height / 2;
	const float title_text_height = render::text::size("a", nullptr, font_default).y;
	const float description_height = render::text::size("a", nullptr, font_default_smaller).y;

	if (description && *description) {
		const float top = center_y - (title_text_height + description_height) / 2; // title and description stacked, centered together
		render::text::draw(drawlist, ImVec2(text_x, top), text_color, title, render::text::label_end(title), font_default);
		render::text::draw(drawlist, ImVec2(text_x, top + title_text_height), text_color, description, nullptr, font_default_smaller);
	}
	else
		render::text::draw(drawlist, ImVec2(text_x, center_y - title_text_height / 2), text_color, title, render::text::label_end(title), font_default);
}

void celosia::render::groupbox::begin(const char* title, const char* description, e_group_layout layout) {
	ImDrawList* drawlist_window = core::drawlist();
	ImVec2 offset, offset_max, offset_size;
	rect(layout, &offset, &offset_max, &offset_size);
	const float height = title_height(description);

	body(drawlist_window, offset, offset_max, title, description);
	core::set_cursor(ImVec2(offset.x + style::frame::size_padding.x, offset.y + style::frame::size_padding.y + height));
	core::push_id(ui::tab_current.c_str()); // the scroll area is per tab, titles can repeat in other tabs without sharing it (its scroll)
	const ImGuiID child = core::id(title);
	core::pop_id();
	accessibility::begin(ImHashStr("##groupbox", 0, child), accessibility::e_role::group, title, { .help = description });
	scroll_area::begin(child, ImVec2(offset_size.x - style::frame::size_padding.x, offset_size.y - height - (2 * style::frame::size_padding.y)));
	core::surface()->margin = style::frame::size_padding.x; // the same as on the left
	tab_content.children.push_back(core::drawlist());
}

void celosia::render::groupbox::end() {
	index += 1;
	scroll_area::end();
	accessibility::end();
}
