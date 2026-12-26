#include "../ui.h"
#include <tuple>

static celosia::style::themes::t_theme target; // what set() was last given, active eases towards it

// the theme with a few strong colors in place of its own, its sizes stay. black and white, whichever way around is closer to it,
// or the colors the system has for this
static void raise_contrast(celosia::style::themes::t_theme& theme) {
	using namespace celosia::style;
	const auto& system = celosia::platform::preferences();
	const bool own = system.high_contrast && system.text.value.w > 0.f;
	const bool light = themes::luminance(theme.background) > 0.4f;
	theme.background = own ? system.background : light ? t_color(255, 255, 255) : t_color(0, 0, 0);
	theme.text = own ? system.text : light ? t_color(0, 0, 0) : t_color(255, 255, 255);
	theme.background_darker = theme.idle = theme.frame_fill = theme.frame_border = theme.background;
	theme.hovered = theme.active = t_color(lerp(theme.background.value, theme.text.value, 0.25f));
	theme.held = t_color(lerp(theme.background.value, theme.text.value, 0.35f));
	theme.glass_floor = 1.f;

	const t_tone text = tones::text, accent = tones::accent, faint = t_tone(tones::text).alpha(0.5f);
	const t_states border = { text, accent, accent };
	theme.button.border = theme.tab.border = theme.checkbox.border = theme.combo.border = theme.text_box.border = border;
	theme.segmented.border = theme.groupbox.border = theme.popup.border = theme.card.border = text;
	theme.card.fill = tones::background;
	theme.ask.border = accent;
	theme.effects = { 0.f, 0.f, 0.f, 0.f, 0.f };
	theme.toggle.track = theme.slider.track = { faint, faint, faint };
	theme.progress.track = theme.spinner.track = theme.underline_tabs.track = theme.menu.separator = faint;
	theme.combo.arrow = theme.menu.shortcut = theme.toggle.knob = theme.fold.about = theme.fold.arrow = theme.fold.done = text;
	theme.combo.row.held = theme.menu.row.held = tones::held;
	theme.underline_tabs.text = theme.icon_button.icon = theme.titlebar.icon = { text, text, text };
	theme.text_box.hint = t_tone(tones::text).alpha(0.75f);
	theme.scrollbar.grab = theme.text_box.scrollbar = { text, accent, accent };
	theme.groupbox.title_start = theme.combo.row_picked = accent;
	theme.markdown.link_line = accent;
	theme.markdown.language = theme.markdown.quote = theme.markdown.marker = theme.markdown.block_border = text;
	theme.markdown.quote_bar = theme.markdown.line = faint;
	theme.markdown.code_fill = t_tone(tones::text).alpha(0.2f);
	for (t_tone* const word : { &theme.code.keyword, &theme.code.type, &theme.code.function, &theme.code.text, &theme.code.value, &theme.code.special, &theme.diff.plus, &theme.diff.minus })
		*word = word->mix(tones::text, 0.4f);
	theme.code.comment = t_tone(tones::text).alpha(0.8f);
	theme.diff.number = theme.diff.fold_text = theme.files.about = theme.files.folder = theme.files.file = theme.table.faint = theme.table.name = text;
	theme.table.line = faint;
	theme.popup.tint = tones::panel;
	theme.dialog.behind = t_color(0, 0, 0, 200);
	theme.snap.border = accent;
	theme.drop.fill = theme.drop.fill_here = t_tone(tones::text).alpha(0.f);
	theme.drop.fill_over = tones::background;
	theme.drop.border = text;
	theme.picture.text = theme.picture.border = theme.attachment.border = theme.attachment.about = text;
	theme.attachment.fill = { tones::background, tones::background, tones::background };
	theme.attachment.remove.idle = tones::background;
	theme.attachment.track = faint;
	theme.focus.thickness = larger(theme.focus.thickness, 3.f);
	theme.disabled = larger(theme.disabled, 0.6f);
}

static const celosia::style::themes::t_theme& goal_theme() {
	static celosia::style::themes::t_theme contrast;
	if (!celosia::accessibility::more_contrast)
		return target;
	contrast = target;
	raise_contrast(contrast);
	return contrast;
}

void celosia::style::themes::initialize() {
	dark.name = "dark";
	dark.text = t_color(255, 255, 255, 255);
	dark.background = t_color(12, 12, 12, 180);
	dark.background_darker = t_color(10, 10, 10, 200);
	dark.idle = t_color(18, 18, 18, 255);
	dark.hovered = t_color(64, 64, 64, 255);
	dark.held = t_color(16, 16, 16, 255);
	dark.active = t_color(28, 28, 28, 255);
	dark.frame_border = t_color(0, 0, 0, 0);
	dark.frame_fill = t_color(16, 16, 16, 255);

	light.name = "light";
	light.text = t_color(18, 18, 18, 255);
	light.background = t_color(242, 242, 245, 190);
	light.background_darker = t_color(226, 226, 230, 210);
	light.idle = t_color(252, 252, 252, 255);
	light.hovered = t_color(205, 205, 212, 255);
	light.held = t_color(190, 190, 198, 255);
	light.active = t_color(235, 235, 240, 255);
	light.frame_border = t_color(0, 0, 0, 0);
	light.frame_fill = t_color(236, 236, 240, 255);
	light.glass_floor = 0.6f;

	// flat: greys, thin lines and the accent only where something is on or picked. nothing in it moves by itself
	graphite = dark;
	graphite.name = "graphite";
	graphite.text = t_color(226, 228, 232, 255);
	graphite.background = t_color(22, 23, 25, 255);
	graphite.background_darker = t_color(30, 31, 34, 255);
	graphite.idle = t_color(39, 41, 45, 255);
	graphite.hovered = t_color(52, 54, 59, 255);
	graphite.held = t_color(33, 35, 38, 255);
	graphite.active = t_color(46, 48, 53, 255);
	graphite.frame_fill = t_color(37, 38, 42, 255);
	graphite.sizes.border = 1.f;
	graphite.effects = { 0.f, 0.f, 0.f, 0.f, 0.f };
	graphite.groupbox.title_start = graphite.groupbox.title_end = tones::frame;
	graphite.groupbox.title_minimal = tones::panel;
	graphite.groupbox.border = t_tone(tones::text).alpha(0.08f);
	graphite.popup.tint = tones::idle; // over the panels without a shadow, so it's lighter and has more of a line
	graphite.popup.border = t_tone(tones::text).alpha(0.16f);
	graphite.combo.row.idle = t_tone(tones::hovered).alpha(0.f);
	graphite.combo.row_picked = t_tone(tones::accent).alpha(0.3f);
	graphite.scrollbar.track = t_tone(tones::text).alpha(0.f);
	graphite.scrollbar.grab = { t_tone(tones::text).alpha(0.16f), t_tone(tones::text).alpha(0.3f), t_tone(tones::text).alpha(0.4f) };
}

static const bool there = [] { // the themes, before main() begins
	using namespace celosia::style::themes;
	initialize();
	set(dark, true);
	return true;
}();

// puts the sizes that are different from before where the widgets read them
static void use_sizes(const celosia::style::themes::t_sizes& now, const celosia::style::themes::t_sizes& before) {
	using namespace celosia::style;
	const auto round_to = [](int& to, float size, float last) { if (size != last) to = (int)rounded(size * scale); };
	const auto use = [](float& to, float size, float last) { if (size != last) to = size * scale; };
	const auto cut = [](float& to, float size, float last) { if (size != last) to = whole(size * scale + 0.001f); }; // like set_scale() does
	round_to(general::rounding, now.rounding, before.rounding);
	round_to(general::rounding_window, now.rounding_window, before.rounding_window);
	round_to(general::rounding_popup, now.rounding_popup, before.rounding_popup);
	use(general::padding.x, now.padding_x, before.padding_x);
	use(general::padding.y, now.padding_y, before.padding_y);
	use(general::spacing.x, now.spacing_x, before.spacing_x);
	use(general::spacing.y, now.spacing_y, before.spacing_y);
	cut(general::inner_spacing.x, now.inner_spacing_x, before.inner_spacing_x);
	cut(general::inner_spacing.y, now.inner_spacing_y, before.inner_spacing_y);
	use(frame::size_padding.x, now.frame_padding_x, before.frame_padding_x);
	use(frame::size_padding.y, now.frame_padding_y, before.frame_padding_y);
	use(frame::border_size, now.border, before.border);
	use(scrollbar::width, now.scrollbar, before.scrollbar);
	use(layout::gap, now.gap, before.gap);
	use(titlebar::height, now.titlebar, before.titlebar);
	use(sidebar::width, now.sidebar, before.sidebar);
	use(groupbox::height, now.groupbox_title, before.groupbox_title);
}

static celosia::style::themes::t_fills apps; // what the app had in style::fills where the theme has its own now

// the same with the shaders
static void use_fills(const celosia::style::themes::t_fills& now, const celosia::style::themes::t_fills& before) {
	using namespace celosia;
	for (const auto& [name, at, used] : style::themes::all_fills) {
		const std::optional<effects::t_fill>& to = now.*at, & last = before.*at;
		if (to ? last && effects::same(*to, *last) : !last)
			continue;
		if (!last)
			apps.*at = *used;
		if (to) {
			*used = *to;
			used->file = name; // for the tools, that's where it's from
			used->line = 0;
		}
		else if (effects::same(*used, *last)) // or the app has set another one since
			*used = (apps.*at).value_or(effects::t_fill());
	}
}

t_typeface* celosia::style::themes::t_font::get() const { return size > 0.f ? resources::fonts::get(name, size) : resources::fonts::get(name); }

void celosia::style::themes::set(const t_theme& theme, bool instant) {
	target = theme;
	version++;
	active.name = theme.name;
	active.fonts = theme.fonts;
	active.icons = theme.icons;
	use_fills(theme.fills, active.fills);
	active.fills = theme.fills;
	if (theme.accent.value.w > 0.f)
		general::main_color = active.accent = theme.accent;
	if (instant)
		use_sizes(theme.sizes, active.sizes);
	if (instant)
		active = goal_theme();
}

const celosia::style::themes::t_theme& celosia::style::themes::chosen() { return target; }

static auto in_use() { // everything that set() and update() change
	using namespace celosia::style;
	return std::tie(target, themes::active, general::main_color, general::accent, general::rounding, general::rounding_window, general::rounding_popup, general::padding, general::spacing, general::inner_spacing,
		frame::size_padding, frame::border_size, scrollbar::width, layout::gap, titlebar::height, sidebar::width, groupbox::height,
		fills::window, fills::panel, fills::popup, fills::title, fills::button, fills::tab, fills::frame, fills::accent, apps);
}
template<class... T> static std::tuple<T...> copy(const std::tuple<T&...>& values) { return values; }

void celosia::style::themes::try_out(const std::function<void()>& f) {
	const auto before = copy(in_use());
	f();
	in_use() = before;
	version++; // something may have been made for the last one
	apply();
}

namespace celosia::style::themes {
	static constexpr t_color t_theme::* eased[] = { // these colors take a while to change, the rest switches at once
		&t_theme::background, &t_theme::background_darker, &t_theme::frame_border, &t_theme::frame_fill,
		&t_theme::idle, &t_theme::held, &t_theme::hovered, &t_theme::active, &t_theme::text,
	};
}

void celosia::style::themes::swap(t_theme& a, t_theme& b) {
	struct t_all { t_look look; std::string name; t_color colors[std::size(eased) + 1]; t_sizes sizes; t_fonts fonts; t_icons icons; t_fills fills; float glass_floor; };
	static_assert(sizeof(t_all) == sizeof(t_theme), "what's new in a theme has to change places too");
	using std::swap;
	ui::swap_bytes((t_look*)&a, (t_look*)&b, sizeof(t_look));
	ui::swap_bytes(&a.sizes, &b.sizes, sizeof(t_sizes));
	ui::swap_bytes(&a.fills, &b.fills, sizeof(t_fills));
	for (t_color t_theme::* color : eased)
		swap(a.*color, b.*color);
	swap(a.accent, b.accent);
	swap(a.name, b.name);
	swap(a.glass_floor, b.glass_floor);
	for (size_t i = 0; i < sizeof(t_fonts) / sizeof(t_font); i++) {
		t_font& one = ((t_font*)&a.fonts)[i], & other = ((t_font*)&b.fonts)[i];
		swap(one.name, other.name);
		swap(one.size, other.size);
	}
	for (size_t i = 0; i < sizeof(t_icons) / sizeof(std::string); i++)
		swap(((std::string*)&a.icons)[i], ((std::string*)&b.icons)[i]);
}

void celosia::style::themes::update() {
	reload_changed();
	const t_theme& target = goal_theme();
	const scoped who(core::costs::because, "the theme");
	const float close = 0.0005f; // it never gets all the way there otherwise, less than a step of an 8 bit color
	const float t = 1.f - expf(-animations::delta_time * ui::shared_step * lerp_speed); // the same share of the way each second, whatever the frame rate and however many windows there are
	for (t_color t_theme::* color : eased) {
		const t_vec4 from = (active.*color).value, to = (target.*color).value;
		if (from.x == to.x && from.y == to.y && from.z == to.z && from.w == to.w)
			continue;
		const float left = larger(larger(fabsf(to.x - from.x), fabsf(to.y - from.y)), larger(fabsf(to.z - from.z), fabsf(to.w - from.w)));
		(active.*color).value = left < close ? to : lerp(from, to, t);
		ui::animate();
	}
	// what the widgets make of it, a struct of floats
	t_look& look = active;
	const t_look& goal = target;
	if (memcmp(&look, &goal, sizeof(t_look)) != 0) {
		float* from = (float*)&look;
		const float* to = (const float*)&goal;
		for (size_t i = 0; i < sizeof(t_look) / sizeof(float); i++)
			from[i] = fabsf(to[i] - from[i]) < close ? to[i] : lerp(from[i], to[i], t);
		ui::animate();
	}
	if (memcmp(&active.sizes, &target.sizes, sizeof(t_sizes)) != 0) {
		const t_sizes before = active.sizes;
		float* from = (float*)&active.sizes;
		const float* to = (const float*)&target.sizes;
		for (size_t i = 0; i < sizeof(t_sizes) / sizeof(float); i++)
			from[i] = fabsf(to[i] - from[i]) < 0.02f || accessibility::less_motion ? to[i] : lerp(from[i], to[i], t);
		use_sizes(active.sizes, before);
		ui::animate();
	}
	active.glass_floor = fabsf(target.glass_floor - active.glass_floor) < close ? target.glass_floor : lerp(active.glass_floor, target.glass_floor, t);
	apply();
}

float celosia::style::window::glass_cover() {
	return lerp(themes::active.glass_floor, 1.f, glass_opacity);
}

float celosia::style::window::glass_alpha(float alpha) {
	const float glass = themes::active.effects.glass;
	return glass >= 1.f ? alpha : lerp(1.f, alpha, larger(glass, 0.f));
}

t_color celosia::style::window::background_color() {
	t_color color = themes::active.background;
	if (background == blur) // the theme's alpha alone hides most of the blurred desktop
		color.value.w *= glass_cover();
	color.value.w = glass_alpha(color.value.w);
	return color;
}

void celosia::style::keep_in_limits() {
	window::glass_blur = clamp(window::glass_blur, limits::glass_blur_min * scale, limits::glass_blur_max * scale);
	window::glass_opacity = clamp(window::glass_opacity, limits::glass_opacity_min, 1.f);
	window::noise = clamp(window::noise, 0.f, limits::noise_max);

	t_vec4& color = general::main_color.value;
	float h, s, v;
	to_hsv(color.x, color.y, color.z, h, s, v);
	if (s < limits::saturation_min || v < limits::value_min) // a color already in limits isn't round tripped, it stays exactly as set
		from_hsv(h, larger(s, limits::saturation_min), larger(v, limits::value_min), color.x, color.y, color.z);
	color.w = 1.f; // never see-through, the titles and checkmarks would fade into what's behind them
}

void celosia::style::apply() {
	keep_in_limits();
	const auto& system = platform::preferences();
	if (!accessibility::more_contrast)
		general::accent = themes::readable(general::main_color, themes::active.background, limits::accent_contrast_min); // follows the theme as it eases
	else if (system.high_contrast && system.text.value.w > 0.f)
		general::accent = themes::readable(system.accent, themes::active.background, limits::accent_contrast_min);
	else
		general::accent = themes::readable(general::main_color, themes::active.background, 7.f);

	const themes::t_theme& theme = themes::active;
	tones::colors[tones::accent.index] = general::accent;
	tones::colors[tones::accent_end.index] = themes::rgb_accent(general::accent);
	tones::colors[tones::on_accent.index] = themes::text_on(general::accent);
	tones::colors[tones::text.index] = theme.text;
	tones::colors[tones::idle.index] = theme.idle;
	tones::colors[tones::hovered.index] = theme.hovered;
	tones::colors[tones::held.index] = theme.held;
	tones::colors[tones::active.index] = theme.active;
	tones::colors[tones::panel.index] = theme.background_darker;
	tones::colors[tones::frame.index] = theme.frame_fill;
	tones::colors[tones::background.index] = theme.background;
	tones::colors[tones::window.index] = window::background_color();
}

float celosia::style::window::rounding() {
	return platform::window_state() == platform::window_normal ? (float)general::rounding_window : 0.f;
}

struct t_scaled { // a size that follows the scale
	enum e_whole { any, rounded, cut } whole; // pixels
	float* size = nullptr;
	int* pixels = nullptr; // or this

	constexpr t_scaled(float& size, e_whole whole = any) : whole(whole), size(&size) {}
	constexpr t_scaled(int& pixels) : whole(rounded), pixels(&pixels) {}
	float get() const { return size ? *size : (float)*pixels; }
	void set(float to) const { size ? (void)(*size = to) : (void)(*pixels = (int)to); }
};
namespace {
	using namespace celosia::style;
	constexpr t_scaled scaled[] = { // shared by the windows of an app
		general::rounding, general::rounding_window, general::rounding_popup, general::padding.x, general::padding.y, general::spacing.x, general::spacing.y,
		{ general::inner_spacing.x, t_scaled::cut }, { general::inner_spacing.y, t_scaled::cut }, { general::popup_margin, t_scaled::cut },
		scrollbar::width, { scrollbar::rounding, t_scaled::cut }, { scrollbar::grab_min, t_scaled::cut }, window::glass_blur, layout::gap,
		titlebar::height, titlebar::button_size, titlebar::padding, sidebar::width, frame::size_padding.x, frame::size_padding.y, frame::border_size,
		frame::tab_switch_animation_max, groupbox::height, groupbox::padding,
	};
	constexpr t_scaled scaled_window[] = { { celosia::ui::size.x, t_scaled::rounded }, { celosia::ui::size.y, t_scaled::rounded } };
}

// for a size in whole pixels: what it was before rounding, so going to another scale and back ends where it started. one that
// was changed since the last time is taken as it is now
struct t_exact { float size, whole; };
static std::array<t_exact, count(scaled)> exact{};
static std::array<t_exact, count(scaled_window)> exact_window{};

static void scale_size(const t_scaled& size, t_exact& exact, float factor) {
	if (size.whole == t_scaled::any) {
		size.set(size.get() * factor);
		return;
	}
	if (exact.whole != size.get())
		exact.size = size.get();
	exact.size *= factor;
	exact.whole = size.whole == t_scaled::rounded ? (float)rounded(exact.size) : whole(exact.size + 0.001f); // a thousandth more before cutting off, or 3 can come back as 2.9999 and be cut to 2
	size.set(exact.whole);
}

void celosia::style::set_scale(float new_scale) {
	if (new_scale <= 0.f || new_scale == scale)
		return;
	const float factor = new_scale / scale;
	scale = new_scale;
	for (size_t i = 0; i < exact.size(); i++)
		scale_size(scaled[i], exact[i], factor);
	for (size_t i = 0; i < exact_window.size(); i++)
		scale_size(scaled_window[i], exact_window[i], factor);
	apply();
}

// the windows of an app share its sizes, so they're scaled on the way to one that has another scale. always from the ones
// something set, or going there and back every frame would add up to something
struct t_sizes_at {
	float scale;
	std::array<float, count(scaled)> sizes;
};
static t_sizes_at last_set{}, last_scaled{};
static std::array<t_exact, count(scaled)> exact_set{};

static t_sizes_at sizes_now(float scale) {
	t_sizes_at now = { scale };
	for (size_t i = 0; i < now.sizes.size(); i++)
		now.sizes[i] = scaled[i].get();
	return now;
}

void celosia::style::follow_scale(float from) {
	if (scale == from)
		return;
	const t_sizes_at now = sizes_now(from);
	if (now.scale != last_scaled.scale || now.sizes != last_scaled.sizes) {
		last_set = now;
		exact_set = exact;
	}
	exact = exact_set;
	for (size_t i = 0; i < exact.size(); i++) {
		scaled[i].set(last_set.sizes[i]);
		scale_size(scaled[i], exact[i], scale / last_set.scale);
	}
	last_scaled = sizes_now(scale);
}

static const celosia::ui::t_kept shared(celosia::ui::of_look, target, apps, celosia::style::themes::version, exact, last_set, last_scaled, exact_set);
static const celosia::ui::t_kept kept(exact_window);
