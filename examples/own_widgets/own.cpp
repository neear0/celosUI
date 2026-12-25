#include "own.h"

using namespace celosia;
using accessibility::e_role;

// 1. it's clicked

bool lamp(const char* label, bool* on) {
	widgets::t_custom w = widgets::custom(label, {
		.size = { 24.f, 24.f }, // at scale 1, without the label
		.role = e_role::toggle,
		.about = { .state = *on ? accessibility::state_on : 0u },
	});
	if (w.pressed) // clicked, or enter or space
		*on = !*on;
	if (w.visible)
		w.drawlist->AddCircleFilled(w.frame.GetCenter(), 10.f * style::scale, w.ease("light", *on ? style::tones::accent : style::tones::idle));
	return w.pressed;
}

// 2. it only shows something

void sparkline(const char* label, const float* values, int count) {
	const widgets::t_custom w = widgets::custom(label, { .role = e_role::image, .shows_only = true });
	if (!w.visible || count < 2)
		return;
	const t_rect& box = w.frame;
	float highest = values[0], lowest = values[0];
	for (int i = 1; i < count; i++) {
		highest = larger(highest, values[i]);
		lowest = smaller(lowest, values[i]);
	}
	const float range = larger(highest - lowest, 0.001f);
	const auto at = [&](int i) { return t_vec2(box.Min.x + box.GetWidth() * i / (count - 1), box.Max.y - box.GetHeight() * (values[i] - lowest) / range); };
	for (int i = 1; i < count; i++)
		w.drawlist->AddLine(at(i - 1), at(i), style::t_tone(style::tones::accent), 1.5f * style::scale);
}

// 3. it's clicked, and each part of it does something else. the arrow keys work as well

bool rating(const char* label, int* stars) {
	constexpr int most = 5;
	const std::string value = std::to_string(*stars) + " of 5";
	const widgets::t_custom w = widgets::custom(label, { .size = { 110.f, 0.f }, .role = e_role::slider, .about = { .value = value.c_str(), .amount = (float)*stars, .max = most, .step = 1.f } });
	if (!w.visible)
		return false;
	const int before = *stars, under = (int)(w.mouse().x * most * 0.999f) + 1; // the star the mouse is on
	if (w.pressed)
		*stars = under;
	if (double given; accessibility::given_number(w.id, &given))
		*stars = clamp((int)given, 0, most);
	*stars = clamp(*stars + core::focus_key(w.id, keys::right) - core::focus_key(w.id, keys::left), 0, most);

	const float each = w.frame.GetWidth() / most;
	for (int i = 0; i < most; i++) {
		const bool lit = i < *stars;
		const std::string name = "star" + std::to_string(i); // each eases on its own
		t_color color = w.ease(name.c_str(), lit ? style::t_tone(style::tones::accent) : style::t_tone(style::tones::text).alpha(0.2f));
		if (!lit && i < under)
			color.Value.w += 0.3f * w.hovered;
		const float left = w.frame.Min.x + each * i;
		render::text::draw_aligned(w.drawlist, { left, w.frame.Min.y }, { left + each, w.frame.Max.y }, { 0.5f, 0.5f }, color, "\xE2\x98\x85"); // a star
	}
	return *stars != before;
}

// 4. it holds a value, and has a look of its own

bool knob(const char* label, float* v, float min, float max, const char* format) {
	char text[32];
	snprintf(text, sizeof(text), format, *v);
	widgets::t_custom w = widgets::custom(label, { .size = { 56.f, 56.f }, .role = e_role::slider, .about = { .value = text, .amount = *v, .min = min, .max = max } });
	const bool changed = w.slide(v, widgets::slide_turn);
	if (!w.visible)
		return changed;
	snprintf(text, sizeof(text), format, *v);

	const float thickness = knob_look.thickness * style::scale, radius = w.frame.GetWidth() * 0.5f - thickness;
	const float from = 2.356f, to = 7.069f; // open at the bottom
	const float at = from + (to - from) * w.ease("turn", (*v - min) / (max - min), 20.f);
	const t_vec2 center = w.frame.GetCenter();
	const auto arc = [&](float end, const t_color& color, float thick) {
		w.drawlist->PathArcTo(center, radius, from, end, 32);
		w.drawlist->PathStroke(color, 0, thick);
	};
	const core::from_left clockwise(w.frame.Min.x, w.frame.Max.x); // in a ui from the right too
	arc(to, knob_look.track, thickness);
	arc(at, knob_look.fill, thickness + w.hovered * style::scale);
	render::text::draw_aligned(w.drawlist, w.frame.Min, w.frame.Max, { 0.5f, 0.5f }, style::t_tone(style::tones::text), text);
	return changed;
}

void own_widgets() {
	static const float load[] = { 12, 18, 15, 22, 40, 38, 52, 47, 30, 28, 35, 60, 72, 58, 44, 41, 33, 25, 27, 20 };
	bool& lit = variables::config::bools["lit"];
	int& stars = variables::config::ints["stars"];
	float& gain = variables::config::floats["gain"];
	float& bass = variables::config::floats["bass"];

	window::begin("own widgets", t_vec2(0, 0), ui::size);
	render::background();
	render::groupbox::area(t_rect(t_vec2(0, 0), ui::size));
	render::groupbox::begin("Made by the app", "", render::groupbox::e_group_layout::fullscreen);
	lamp("Lamp", &lit);
	sparkline("Load", load, count(load));
	rating("Rating", &stars);
	knob("Gain", &gain, 0.f, 100.f);
	core::same_line(16.f * style::scale);
	{
		style::scoped orange(knob_look.fill, t_color(255, 160, 60)); // only this one
		knob("Bass", &bass, -12.f, 12.f, "%+.0f");
	}
	{
		const widgets::disabled off;
		knob("Off", &gain, 0.f, 100.f); // it fades by itself
	}
	render::groupbox::end();
	window::end();
}
