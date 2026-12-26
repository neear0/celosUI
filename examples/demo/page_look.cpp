#include "garden.h"

using namespace celosia;

// the look: flowers to start from, and the theme, the accent and the glass for going further, all of it only as far as
// style::limits lets it

namespace {
	struct t_choice { int seed; const char* name; const style::themes::t_theme* theme; };
}
static constexpr t_choice choices[] = {
	{ 1, "Violet hour", &style::themes::dark }, { 9725, "Wildfire", &style::themes::dark }, { 13343, "Deep sea", &style::themes::dark },
	{ 9784, "Venom", &style::themes::dark }, { 1906, "Candy", &style::themes::light }, { 1, "Graphite", &style::themes::graphite },
};
static struct { demo::t_flower flowers[std::size(choices)]; } wall;
static const ui::t_kept kept(wall);

static void card(int i, const t_rect& rect) {
	using namespace demo;
	const t_choice& choice = choices[i];
	const t_id id = core::id(choice.name);
	const bool visible = core::add(rect, id);
	const bool on = garden.seed == choice.seed && style::themes::chosen().name == choice.theme->name;
	accessibility::item(accessibility::e_role::button, choice.name, { .state = on ? accessibility::state_picked : 0u });
	if (!visible)
		return;
	bool hovered = false, held = false;
	if (core::button(rect, id, &hovered, &held)) {
		style::themes::set(*choice.theme);
		plant(choice.seed, rect.center());
	}
	const float over = animations::set(animations::key("over", id), hovered ? 1.f : 0.f, 9.f), picked = animations::set(animations::key("picked", id), on ? 1.f : 0.f, 9.f);
	const float rounding = 14.f * style::scale;
	const t_traits of = traits(choice.seed);
	const t_color ground = choice.theme->background;
	const t_colors shown = colors_of(t_color::hsv(of.hue, 0.58f, 1.f), of.spread);
	t_drawlist* const drawlist = core::drawlist();
	if (larger(over, picked) > 0.01f)
		effects::glow(drawlist, rect.min, rect.max, t_color(shown.middle.value.x, shown.middle.value.y, shown.middle.value.z, 0.55f * larger(over, picked)), rounding, 16.f * style::scale);
	drawlist->fill_rect(rect.min, rect.max, ground, rounding);
	const float tall = rect.height();
	drawlist->push_clip(rect.min, rect.max, true);
	wall.flowers[i].grow(choice.seed);
	wall.flowers[i].draw(drawlist, t_vec2(rect.center().x, rect.max.y + tall * 0.12f), tall * (1.02f + 0.07f * over), shown, { .turn = i + (float)now() * (0.15f + 0.5f * over), .wind = 0.7f + over, .fullness = 0.15f, .time = now() + i, .ground = ground });
	drawlist->pop_clip();
	const float line = core::font_size();
	const t_vec4 clear(ground.value.x, ground.value.y, ground.value.z, 0.f), full(ground.value.x, ground.value.y, ground.value.z, 0.95f);
	drawlist->fill_rect(t_vec2(rect.min.x + 1.f, rect.max.y - line * 3.2f), t_vec2(rect.max.x - 1.f, rect.max.y - line * 1.4f), t_color(clear), t_color(clear), t_color(full), t_color(full));
	drawlist->fill_rect(t_vec2(rect.min.x, rect.max.y - line * 1.4f), rect.max, t_color(full), rounding, corners::bottom);
	render::text::draw_aligned(drawlist, t_vec2(rect.min.x, rect.max.y - line * 1.7f), rect.max, t_vec2(0.5f, 0.3f), choice.theme->text, choice.name);
	drawlist->rect(rect.min, rect.max, t_color(lerp(style::t_tone(style::tones::text).alpha(0.14f).get(), shown.middle.value, larger(picked, over * 0.6f))), rounding, (1.f + picked) * style::scale);
	if (style::themes::active.effects.background > 0.f || over > 0.01f)
		moves();
}

static void colors_box(bool flat) {
	const char* const themes[] = { "Dark", "Light", "Graphite" };
	const style::themes::t_theme* const all[] = { &style::themes::dark, &style::themes::light, &style::themes::graphite };
	int theme = 0;
	for (int i = 0; i < count(all); i++)
		if (style::themes::active.name == all[i]->name)
			theme = i;
	if (widgets::segmented("Theme", &theme, themes, count(themes)))
		style::themes::set(*all[theme]);

	t_vec4& main = style::general::main_color.value;
	float color[4] = { main.x, main.y, main.z, main.w };
	bool picked = widgets::swatches("##accent", color, style::presets::accents, count(style::presets::accents));
	core::same_line(style::general::inner_spacing.x);
	picked |= widgets::color_edit("Accent", color, false, style::limits::saturation_min, style::limits::value_min);
	if (picked) { // the flower follows
		main = t_vec4(color[0], color[1], color[2], color[3]);
		demo::garden.color.w = 0.f;
	}

	const char* const titles[] = { "Full", "Minimal" };
	int title = style::groupbox::title_style == style::groupbox::minimal ? 1 : 0;
	if (widgets::segmented("Titles", &title, titles, count(titles)))
		style::groupbox::title_style = title == 1 ? style::groupbox::minimal : style::groupbox::full;

	{
		const widgets::disabled off(flat); // graphite has no grain and no glass
		bool grain = style::window::noise > 0.f && !flat;
		if (widgets::toggle("Film grain", &grain))
			style::window::noise = grain ? style::presets::noise : 0.f;
	}
	widgets::toggle("Keyboard navigation", &core::keyboard_nav); // tab, the arrows, enter, space and escape, see core.h
	widgets::toggle("From right to left", &ui::right_to_left);   // all of it, for arabic and hebrew
	bool still = accessibility::reduced_motion == accessibility::on || (accessibility::reduced_motion == accessibility::follow_system && accessibility::less_motion);
	if (widgets::toggle("Nothing moves by itself", &still))
		accessibility::reduced_motion = still ? accessibility::on : accessibility::off;
}

static void glass_box(bool flat) {
	const widgets::disabled off(flat);
	if (platform::blur_supported()) { // otherwise there's only the shader background
		const char* const backgrounds[] = { "Desktop", "Light" };
		int background = style::window::background == style::window::shader ? 1 : 0;
		if (widgets::segmented("Behind it", &background, backgrounds, count(backgrounds))) {
			style::window::background = background == 1 ? style::window::shader : style::window::blur;
			platform::set_blur(style::window::background == style::window::blur);
		}
	}
	const char* glass_names[count(style::presets::glass)];
	for (int i = 0; i < count(style::presets::glass); i++)
		glass_names[i] = style::presets::glass[i].name;
	int glass = style::presets::glass_current();
	if (widgets::segmented("Glass", &glass, glass_names, count(glass_names)))
		style::presets::set_glass(style::presets::glass[glass]);
	widgets::slider_float("Glass blur", &style::window::glass_blur, style::limits::glass_blur_min * style::scale, style::limits::glass_blur_max * style::scale, "%.0f px");
	if (style::window::background == style::window::blur) // the shader background is opaque, there's nothing behind to see
		widgets::slider_float("Glass opacity", &style::window::glass_opacity, style::limits::glass_opacity_min, 1.f, "%.2f");
	{
		int& corners = style::general::rounding; // the theme's, until another one is picked
		float round = corners / style::scale;
		if (widgets::slider_float("Corners", &round, 0.f, 18.f, "%.0f px"))
			corners = (int)(round * style::scale + 0.5f);
		auto& effects = style::themes::active.effects;
		widgets::slider_float("Light behind it", &effects.background, 0.f, 1.5f, "%.1f");
		widgets::slider_float("Glow", &effects.glow, 0.f, 2.f, "%.1f");
	}
	core::layout(t_vec2(0.f, 6.f * style::scale));
	if (widgets::button("Shake it"))
		demo::shake(core::last.rect.center());
	core::same_line(8.f * style::scale);
	if (widgets::button("Look inside"))
		tools::open();
	widgets::tooltip("F12 in a debug build. Every value of the theme, to change while it runs");
}

void demo::look(const t_rect& room) {
	const float scale = style::scale, gap = 12.f * scale, padding = style::frame::size_padding.x;
	garden.light_place = t_vec2(0.55f, 0.3f);
	const float moved = animations::get(animations::key("groupbox_active_spacing"));
	const float tall = clamp(room.height() * 0.4f, 170.f * scale, 340.f * scale), left = room.min.x + padding, top = room.min.y + 8.f * scale + moved;
	const float each = (room.max.x - left - gap * (count(choices) - 1)) / count(choices);
	for (int i = 0; i < count(choices); i++) {
		const float x = left + (each + gap) * i;
		card(i, t_rect(x, top, x + each, top + tall));
	}

	const bool flat = style::themes::active.name == style::themes::graphite.name;
	const float below = top - moved + tall + 4.f * scale, middle = lerp(room.min.x, ui::size.x, 0.54f);
	render::groupbox::area(t_rect(room.min.x, below, middle, ui::size.y));
	render::groupbox::begin("Style", "The flower takes the accent, whichever it is", render::groupbox::fullscreen);
	colors_box(flat);
	render::groupbox::end();
	render::groupbox::area(t_rect(middle - padding, below, ui::size.x, ui::size.y));
	render::groupbox::begin("Feel", "Glass, corners and light, while it runs", render::groupbox::fullscreen);
	glass_box(flat);
	render::groupbox::end();
}
