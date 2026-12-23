#include "../ui.h"

static celosia::style::themes::t_theme target; // what set() was last given, active eases towards it

void celosia::style::themes::initialize() {
	dark.name = "dark";
	dark.text = ImColor(255, 255, 255, 255);
	dark.background = ImColor(12, 12, 12, 180);
	dark.background_darker = ImColor(10, 10, 10, 200);
	dark.idle = ImColor(18, 18, 18, 255);
	dark.hovered = ImColor(64, 64, 64, 255);
	dark.held = ImColor(16, 16, 16, 255);
	dark.active = ImColor(28, 28, 28, 255);
	dark.frame_border = ImColor(0, 0, 0, 0);
	dark.frame_fill = ImColor(16, 16, 16, 255);

	light.name = "light";
	light.text = ImColor(18, 18, 18, 255);
	light.background = ImColor(242, 242, 245, 190);
	light.background_darker = ImColor(226, 226, 230, 210);
	light.idle = ImColor(252, 252, 252, 255);
	light.hovered = ImColor(205, 205, 212, 255);
	light.held = ImColor(190, 190, 198, 255);
	light.active = ImColor(235, 235, 240, 255);
	light.frame_border = ImColor(0, 0, 0, 0);
	light.frame_fill = ImColor(236, 236, 240, 255);
	light.glass_floor = 0.6f;
}

void celosia::style::themes::set(const t_theme& theme, bool instant) {
	target = theme;
	active.name = theme.name;
	if (instant)
		active = theme;
}

void celosia::style::themes::update() {
	static constexpr ImColor t_theme::* colors[] = { // the members that ease, the rest switch at once
		&t_theme::background, &t_theme::background_darker, &t_theme::frame_border, &t_theme::frame_fill,
		&t_theme::idle, &t_theme::held, &t_theme::hovered, &t_theme::active, &t_theme::text,
	};
	const float close = 0.0005f; // it never gets all the way there otherwise, less than a step of an 8 bit color
	const float t = 1.f - expf(-animations::delta_time * lerp_speed); // the same share of the way each second, whatever the frame rate
	for (ImColor t_theme::* color : colors) {
		const ImVec4 from = (active.*color).Value, to = (target.*color).Value;
		if (from.x == to.x && from.y == to.y && from.z == to.z && from.w == to.w)
			continue;
		const float left = ImMax(ImMax(fabsf(to.x - from.x), fabsf(to.y - from.y)), ImMax(fabsf(to.z - from.z), fabsf(to.w - from.w)));
		(active.*color).Value = left < close ? to : ImLerp(from, to, t);
		ui::animate();
	}
	// what the widgets make of it, a struct of floats
	t_look& look = active;
	const t_look& goal = target;
	if (memcmp(&look, &goal, sizeof(t_look)) != 0) {
		float* from = (float*)&look;
		const float* to = (const float*)&goal;
		for (size_t i = 0; i < sizeof(t_look) / sizeof(float); i++)
			from[i] = fabsf(to[i] - from[i]) < close ? to[i] : ImLerp(from[i], to[i], t);
		ui::animate();
	}
	active.glass_floor = fabsf(target.glass_floor - active.glass_floor) < close ? target.glass_floor : ImLerp(active.glass_floor, target.glass_floor, t);
	apply();
}

float celosia::style::window::glass_cover() {
	return ImLerp(themes::active.glass_floor, 1.f, glass_opacity);
}

ImColor celosia::style::window::background_color() {
	ImColor color = themes::active.background;
	if (background == blur) // the theme's alpha alone hides most of the blurred desktop
		color.Value.w *= glass_cover();
	return color;
}

void celosia::style::keep_in_limits() {
	window::glass_blur = ImClamp(window::glass_blur, limits::glass_blur_min * scale, limits::glass_blur_max * scale);
	window::glass_opacity = ImClamp(window::glass_opacity, limits::glass_opacity_min, 1.f);
	window::noise = ImClamp(window::noise, 0.f, limits::noise_max);

	ImVec4& color = general::main_color.Value;
	float h, s, v;
	ImGui::ColorConvertRGBtoHSV(color.x, color.y, color.z, h, s, v);
	if (s < limits::saturation_min || v < limits::value_min) // a color already in limits isn't round tripped, it stays exactly as set
		ImGui::ColorConvertHSVtoRGB(h, ImMax(s, limits::saturation_min), ImMax(v, limits::value_min), color.x, color.y, color.z);
	color.w = 1.f; // never see-through, the titles and checkmarks would fade into what's behind them
}

void celosia::style::apply() {
	keep_in_limits();
	general::accent = themes::readable(general::main_color, themes::active.background, limits::accent_contrast_min); // follows the theme as it eases

	const themes::t_theme& theme = themes::active;
	tones::colors[tones::accent] = general::accent;
	tones::colors[tones::accent_end] = themes::rgb_accent(general::accent);
	tones::colors[tones::on_accent] = themes::text_on(general::accent);
	tones::colors[tones::text] = theme.text;
	tones::colors[tones::idle] = theme.idle;
	tones::colors[tones::hovered] = theme.hovered;
	tones::colors[tones::held] = theme.held;
	tones::colors[tones::active] = theme.active;
	tones::colors[tones::panel] = theme.background_darker;
	tones::colors[tones::frame] = theme.frame_fill;
	tones::colors[tones::background] = theme.background;
	tones::colors[tones::window] = window::background_color();
}

// scales a size that is kept in whole pixels. it remembers the size before rounding, so going to another scale and back
// ends where it started. a size that was changed since the last time is taken as it is now
template <typename T>
static void scale_whole(T& value, float factor, float (*to_whole)(float)) {
	struct t_exact { float size, whole; };
	static std::unordered_map<const T*, t_exact> sizes;
	t_exact& exact = sizes.try_emplace(&value, t_exact{ (float)value, (float)value }).first->second;
	if (exact.whole != (float)value)
		exact.size = (float)value;
	exact.size *= factor;
	exact.whole = to_whole(exact.size);
	value = (T)exact.whole;
}

float celosia::style::window::rounding() {
	return platform::window_state() == platform::window_normal ? (float)general::rounding_window : 0.f;
}

void celosia::style::set_scale(float new_scale) {
	if (new_scale <= 0.f || new_scale == scale)
		return;
	const float factor = new_scale / scale;
	scale = new_scale;
	// a thousandth more before cutting off, or 3 can come back as 2.9999 and be cut to 2
	const auto round = [factor](auto& value) { scale_whole(value, factor, [](float size) { return (float)IM_ROUND(size); }); };
	const auto trunc = [factor](float& value) { scale_whole(value, factor, [](float size) { return ImTrunc(size + 0.001f); }); };

	round(general::rounding);
	round(general::rounding_window);
	round(general::rounding_popup);
	general::padding *= factor;
	general::spacing *= factor;
	layout::gap *= factor;
	trunc(general::inner_spacing.x);
	trunc(general::inner_spacing.y);
	trunc(general::popup_margin);
	scrollbar::width *= factor;
	trunc(scrollbar::rounding);
	trunc(scrollbar::grab_min);
	window::glass_blur *= factor;
	titlebar::height *= factor;
	titlebar::button_size *= factor;
	round(titlebar::padding);
	sidebar::width *= factor;
	frame::size_padding *= factor;
	frame::border_size *= factor;
	frame::tab_switch_animation_max *= factor;
	groupbox::height *= factor;
	round(groupbox::padding);
	round(ui::size.x);
	round(ui::size.y);
	apply();
}
