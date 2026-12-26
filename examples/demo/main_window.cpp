#include "garden.h"
#include "glow.h"

#include <shaders/burn.h>
#include <shaders/dusk.h>
#include <shaders/shine.h>
#include <shaders/wave.h>

using namespace celosia;

// the window: what's behind everything, the page that's open, and what the pages are made with

void demo::looks() {
	ui::size = t_vec2(1240.f, 780.f);
	style::titlebar::buttons = true;
	style::window::background = style::window::shader; // the light of the flower instead of the desktop, see the page Look
	style::window::noise = 0.03f;
	style::window::glass_blur = 18.f;
	style::sidebar::width = 196.f;
	style::groupbox::title_style = style::groupbox::minimal;

	using style::t_tone;
	namespace tones = style::tones;
	for (style::themes::t_theme* const theme : { &style::themes::dark, &style::themes::light, &style::themes::graphite }) { // the demo's own versions of them
		theme->sizes.rounding = 9.f;
		theme->sizes.rounding_popup = 12.f;
		theme->sizes.border = 1.f;
		theme->sizes.spacing_y = 7.f;
		theme->sizes.inner_spacing_x = 8.f;
		theme->popup.border = theme->groupbox.border = t_tone(tones::text).alpha(0.1f);
		theme->titlebar.fill = t_tone(tones::panel).alpha(0.f);
		theme->groupbox.title_minimal = t_tone(tones::panel).alpha(0.f);
		if (theme == &style::themes::graphite)
			continue;
		theme->button.fill = { t_tone(tones::text).alpha(0.07f), t_tone(tones::text).alpha(0.13f), t_tone(tones::text).alpha(0.05f) };
		theme->button.border = { t_tone(tones::text).alpha(0.1f), t_tone(tones::accent).alpha(0.6f), t_tone(tones::accent).alpha(0.8f) };
		theme->segmented.fill = theme->combo.fill = theme->text_box.fill = t_tone(tones::text).alpha(0.06f);
		theme->segmented.border = t_tone(tones::text).alpha(0.1f);
		theme->text_box.border = theme->combo.border = { t_tone(tones::text).alpha(0.1f), t_tone(tones::text).alpha(0.25f), t_tone(tones::text).alpha(0.25f) };
		theme->markdown.block_fill = t_tone(tones::text).alpha(0.05f);
	}
	style::themes::dark.background = t_color(13, 8, 18, 255);
	style::themes::dark.background_darker = t_color(17, 10, 24, 190);
	style::themes::light.background = t_color(247, 241, 248, 255);
	style::themes::light.background_darker = t_color(255, 252, 255, 190);
	style::themes::set(style::themes::dark, true);
}

void demo::images() { glow_images(); }

float demo::step() { return garden.step; }
double demo::now() { return garden.time; }

void demo::moves() {
	if (garden.step > 0.f || (input::focused() && !accessibility::less_motion)) {
		const style::scoped who(core::costs::because, "the garden");
		ui::animate();
	}
}

void demo::go_to(const char* page) { ui::tab_active = page; }

t_typeface* demo::big(float size) { return resources::fonts::get("bold", size); }

// panels

void demo::begin_panel(const char* name, const t_rect& at) {
	const float moved = animations::get(animations::key("groupbox_active_spacing")); // while another tab opens
	const t_rect rect(at.min + t_vec2(0.f, moved), at.max + t_vec2(0.f, moved));
	const float rounding = style::general::rounding * 1.5f;
	t_drawlist* const drawlist = core::drawlist();
	render::panel(drawlist, rect.min, rect.max, style::themes::active.groupbox.fill, rounding);
	drawlist->rect(rect.min, rect.max, style::themes::active.groupbox.border, rounding, larger(1.f, rounded(style::scale)));

	const float padding = rounded(16.f * style::scale);
	core::push_id(ui::tab_current.c_str());
	const t_id id = core::id(name);
	core::pop_id();
	accessibility::begin(hash("##panel", id), accessibility::e_role::group, name);
	accessibility::extent(rect);
	core::set_cursor(rect.min + t_vec2(padding, padding));
	scroll_area::begin(id, t_vec2(rect.width() - padding * 1.4f, rect.height() - padding * 1.4f)); // the scrollbar is in the margin
	core::surface()->margin = padding * 0.6f;
	render::tab_content.children.push_back(core::drawlist());
}

void demo::end_panel() {
	scroll_area::end();
	accessibility::end();
}

void demo::heading(const char* text, float size, bool shines) {
	t_typeface* const font = big(size);
	const float room = core::room().x;
	const t_vec2 pos = core::cursor(), taken = font->measure(text, nullptr, 0.f, room);
	core::layout(taken);
	const bool visible = core::add(t_rect(pos, pos + taken), 0);
	accessibility::item(accessibility::e_role::heading, text);
	if (!visible)
		return;
	const bool shader = shines && effects::begin(core::drawlist(), pos, pos + taken, shaders::shine{ .light = colors().tip, .speed = 0.16f, .width = 0.5f, .fps = 30.f });
	core::drawlist()->text(pos, style::t_tone(style::tones::text), text, nullptr, { .font = font, .wrap_width = room });
	if (shader)
		effects::end(core::drawlist());
}

void demo::faint(const char* text) {
	const style::scoped opacity(style::opacity, style::opacity * 0.66f);
	widgets::paragraph(text);
}

bool demo::main_button(const char* label, float width) {
	const t_colors of = colors();
	const style::scoped burns(style::fills::button, shaders::burn{ .low = of.tip, .high = effects::theme::accent });
	const style::scoped text(style::themes::active.button.text, style::tones::on_accent);
	return widgets::button(label, t_vec2(width > 0.f ? width : core::room().x, 0.f));
}

// the wave

void demo::shake(t_vec2 from, float strength) {
	if (accessibility::less_motion || core::trial || style::themes::active.effects.glass <= 0.f)
		return;
	garden.wave_from = from;
	garden.wave_age = 0.f;
	garden.wave_strength = strength;
}

void demo::draw_wave() {
	if (garden.wave_age >= 1.f)
		return;
	if (!core::trial)
		garden.wave_age += garden.step * 0.85f;
	moves();
	const t_rect window = core::window_rect();
	core::t_surface* const surface = core::begin_surface(hash("##wave"), core::t_surface::popup, window.min, window.size(), t_vec2(0.f, 0.f));
	surface->shown = true;
	const float slower = 1.f - (1.f - garden.wave_age) * (1.f - garden.wave_age); // it's fast at first
	effects::draw(&surface->drawlist, window.min, window.max, shaders::wave{ .from = garden.wave_from / window.size(), .age = saturate(slower), .strength = garden.wave_strength, .light = colors().tip });
	core::end_surface();
}

static void sky() { // the background follows the flower, the theme and the page
	using namespace demo;
	const bool flat = style::themes::active.effects.background <= 0.01f;
	const auto towards = [](const char* name, float goal) { return animations::set(animations::key(name), goal, 0.8f); };
	const bool bright = ui::tab_current == pages[0];
	const float light = towards("sky", bright ? 1.f : 0.42f);
	const t_vec2 place(towards("sky x", garden.light_place.x), towards("sky y", garden.light_place.y));
	if (style::window::background == style::window::blur || flat)
		style::fills::window = {};
	else
		style::fills::window = shaders::dusk{ .light = effects::theme::accent, .warm = colors().tip, .place = place, .strength = light * style::themes::active.effects.background + garden.flash * 0.8f, .fps = garden.flash > 0.02f ? 0.f : 20.f };
}

static void page(const t_rect& room) {
	using namespace demo;
	const std::string& open = ui::tab_current;
	if (open == pages[0]) bloom(room);
	else if (open == pages[1]) sparks(room);
	else if (open == pages[2]) fireworks(room);
	else if (open == pages[3]) seeds(room);
	else if (open == pages[4]) exhibits(room);
	else if (open == pages[5]) look(room);
}

void demo::window() {
	if (!core::trial) {
		garden.step = garden.last_time >= 0.0 && !accessibility::less_motion ? clamp((float)(effects::time - garden.last_time), 0.f, 0.05f) : 0.f; // it doesn't jump when it was in the way
		garden.last_time = effects::time;
		garden.time += garden.step;
	}
	core::costs::count(true); // for what's under the tabs
	grow();
	sky();
	wear();

	celosia::window::begin(variables::title.name.c_str(), t_vec2(0.f, 0.f), ui::size);
	render::background();
	const t_rect room(t_vec2(style::sidebar::width, style::titlebar::height), ui::size - t_vec2(style::general::padding.x, style::general::padding.y));
	render::begin_tab_content();
	page(room);
	draw_embers(core::drawlist());
	render::end_tab_content();
	render::titlebar();
	sidebar();
	celosia::window::end();

	actions();
	draw_wave();
}
