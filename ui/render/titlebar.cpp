#include "../ui.h"
#include "../resources/shaping.h"

enum class e_button { minimize, maximize, close };

static void icon(ImDrawList* drawlist, e_button button, ImVec2 center, ImU32 color) {
	const celosia::style::themes::t_icons& icons = celosia::style::themes::active.icons;
	const bool normal = celosia::platform::window_state() == celosia::platform::window_normal;
	if (celosia::render::icon(drawlist, button == e_button::minimize ? icons.minimize : button == e_button::close ? icons.close : normal ? icons.maximize : icons.restore, center, celosia::core::font_size(), color))
		return;
	const float half = IM_ROUND(5.f * celosia::style::scale), thickness = ImMax(1.f, IM_ROUND(celosia::style::scale));
	const ImVec2 middle(IM_TRUNC(center.x) + 0.5f, IM_TRUNC(center.y) + 0.5f), corner(half, half);
	if (button == e_button::minimize)
		drawlist->AddLine(middle - ImVec2(half, 0.f), middle + ImVec2(half, 0.f), color, thickness);
	else if (button == e_button::close) {
		drawlist->AddLine(middle - corner, middle + corner, color, thickness);
		drawlist->AddLine(middle + ImVec2(half, -half), middle + ImVec2(-half, half), color, thickness);
	}
	else if (celosia::platform::window_state() == celosia::platform::window_normal)
		drawlist->AddRect(middle - corner, middle + corner, color, 0.f, 0, thickness);
	else { // two, one behind the other
		const float shift = IM_ROUND(half * 0.4f);
		const ImVec2 min = middle - corner, max = middle + corner;
		drawlist->AddRect(ImVec2(min.x, min.y + shift), ImVec2(max.x - shift, max.y), color, 0.f, 0, thickness);
		const ImVec2 behind[] = { ImVec2(min.x + shift, min.y + shift), ImVec2(min.x + shift, min.y), ImVec2(max.x, min.y), ImVec2(max.x, max.y - shift), ImVec2(max.x - shift, max.y - shift) };
		drawlist->AddPolyline(behind, IM_ARRAYSIZE(behind), color, 0, thickness);
	}
}

static void buttons() {
	using namespace celosia;
	const style::t_look::t_titlebar& look = style::themes::active.titlebar;
	const float size = IM_TRUNC(style::titlebar::button_size), gap = IM_TRUNC((style::titlebar::height - size) * 0.5f);
	ImVec2 pos(ui::size.x - gap - size, gap);
	const char* names[] = { "##minimize", "##maximize", "##close" };
	for (const e_button button : { e_button::close, e_button::maximize, e_button::minimize }) {
		if (button != e_button::close && !style::titlebar::buttons || button == e_button::maximize && !platform::resizable || button == e_button::minimize && windows::stays_above())
			continue;
		const ImRect bb(pos, pos + ImVec2(size, size));
		pos.x -= size + IM_TRUNC(gap * 0.5f);
		const ImGuiID id = core::id(names[(int)button]);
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
	ImDrawList* drawlist_window = core::drawlist();
	const style::t_look::t_titlebar& look = style::themes::active.titlebar;
	render::panel(drawlist_window, ImVec2(0, 0), ImVec2(ui::size.x, style::titlebar::height), look.fill, style::window::rounding());

	ImFont* font = style::themes::active.fonts.title.get();
	const char* const name = variables::title.name.c_str(), * const accent = variables::title.accent.c_str();
	const ImVec2 name_size = render::text::size(name, nullptr, font);
	const float y_center = (style::titlebar::height - name_size.y) / 2, x = style::frame::size_padding.x;
	const bool accent_first = resources::shaping::goes_left(variables::title.name, core::mirrored()) != core::mirrored(); // the two read as one, on the side of the ui's that they start at

	render::text::draw(drawlist_window, ImVec2(accent_first ? x + render::text::size(accent, nullptr, font).x : x, y_center), look.text, name, nullptr, font);
	render::text::draw(drawlist_window, ImVec2(accent_first ? x : x + name_size.x, y_center), look.accent, accent, nullptr, font);
	if (style::titlebar::buttons || !windows::is_first()) // the app's other windows can always be closed
		buttons();
}
