#include "../ui.h"
#include "../resources/shaping.h"

enum class e_button { minimize, maximize, close };

static void icon(t_drawlist* drawlist, e_button button, t_vec2 center, t_rgba color) {
	const celosia::style::themes::t_icons& icons = celosia::style::themes::active.icons;
	const bool normal = celosia::platform::window_state() == celosia::platform::window_normal;
	if (celosia::render::icon(drawlist, button == e_button::minimize ? icons.minimize : button == e_button::close ? icons.close : normal ? icons.maximize : icons.restore, center, celosia::core::font_size(), color))
		return;
	const float half = rounded(5.f * celosia::style::scale), thickness = larger(1.f, rounded(celosia::style::scale));
	const t_vec2 middle(whole(center.x) + 0.5f, whole(center.y) + 0.5f), corner(half, half);
	if (button == e_button::minimize)
		drawlist->AddLine(middle - t_vec2(half, 0.f), middle + t_vec2(half, 0.f), color, thickness);
	else if (button == e_button::close) {
		drawlist->AddLine(middle - corner, middle + corner, color, thickness);
		drawlist->AddLine(middle + t_vec2(half, -half), middle + t_vec2(-half, half), color, thickness);
	}
	else if (celosia::platform::window_state() == celosia::platform::window_normal)
		drawlist->AddRect(middle - corner, middle + corner, color, 0.f, 0, thickness);
	else { // two, one behind the other
		const float shift = rounded(half * 0.4f);
		const t_vec2 min = middle - corner, max = middle + corner;
		drawlist->AddRect(t_vec2(min.x, min.y + shift), t_vec2(max.x - shift, max.y), color, 0.f, 0, thickness);
		const t_vec2 behind[] = { t_vec2(min.x + shift, min.y + shift), t_vec2(min.x + shift, min.y), t_vec2(max.x, min.y), t_vec2(max.x, max.y - shift), t_vec2(max.x - shift, max.y - shift) };
		drawlist->AddPolyline(behind, count(behind), color, 0, thickness);
	}
}

static void buttons() {
	using namespace celosia;
	const style::t_look::t_titlebar& look = style::themes::active.titlebar;
	const float size = whole(style::titlebar::button_size), gap = whole((style::titlebar::height - size) * 0.5f);
	t_vec2 pos(ui::size.x - gap - size, gap);
	const char* names[] = { "##minimize", "##maximize", "##close" };
	for (const e_button button : { e_button::close, e_button::maximize, e_button::minimize }) {
		if (button != e_button::close && !style::titlebar::buttons || button == e_button::maximize && !platform::resizable || button == e_button::minimize && windows::stays_above())
			continue;
		const t_rect bb(pos, pos + t_vec2(size, size));
		pos.x -= size + whole(gap * 0.5f);
		const t_id id = core::id(names[(int)button]);
		const bool visible = core::add(bb, id, core::item_no_focus);
		const accessibility::t_words& words = accessibility::words;
		accessibility::item(accessibility::e_role::button, button == e_button::minimize ? words.minimize : button == e_button::close ? words.close : platform::window_state() == platform::window_normal ? words.maximize : words.restore);
		if (!visible)
			continue;
		if (button == e_button::maximize && core::popup_count() == 0 && platform::window_state() != platform::window_fullscreen)
			platform::maximize_button = core::in_window(bb);
		bool hovered, held;
		const bool pressed = core::button(bb, id, &hovered, &held, core::item_no_focus);
		widgets::render_frame_animated(id, bb.Min, bb.Max, (button == e_button::close ? look.close : look.button).get(hovered, held && hovered), (float)style::general::rounding);
		icon(core::drawlist(), button, bb.GetCenter(), button == e_button::close && hovered ? look.close_icon : look.icon.get(hovered, held));
		if (!pressed)
			continue;
		if (button == e_button::minimize)
			platform::minimize();
		else if (button == e_button::close)
			platform::close();
		else
			platform::window_state() == platform::window_normal ? platform::maximize() : platform::restore();
	}
}

void celosia::render::titlebar() {
	t_drawlist* drawlist_window = core::drawlist();
	const style::t_look::t_titlebar& look = style::themes::active.titlebar;
	render::panel(drawlist_window, t_vec2(0, 0), t_vec2(ui::size.x, style::titlebar::height), look.fill, style::window::rounding());

	t_typeface* font = style::themes::active.fonts.title.get();
	const char* const name = variables::title.name.c_str(), * const accent = variables::title.accent.c_str();
	const t_vec2 name_size = render::text::size(name, nullptr, font);
	const float y_center = (style::titlebar::height - name_size.y) / 2, x = style::frame::size_padding.x;
	const bool accent_first = resources::shaping::goes_left(variables::title.name, core::mirrored()) != core::mirrored(); // the two read as one, on the side of the ui's that they start at

	render::text::draw(drawlist_window, t_vec2(accent_first ? x + render::text::size(accent, nullptr, font).x : x, y_center), look.text, name, nullptr, font);
	render::text::draw(drawlist_window, t_vec2(accent_first ? x : x + name_size.x, y_center), look.accent, accent, nullptr, font);
	if (style::titlebar::buttons || !windows::is_first()) // the app's other windows can always be closed
		buttons();
}
