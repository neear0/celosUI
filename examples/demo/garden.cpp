#include "garden.h"
#include "glow.h"

using namespace celosia;

static const ui::t_kept kept(demo::garden);
static constexpr size_t most_embers = 6000;

float demo::roll() {
	uint32_t& dice = garden.dice;
	dice ^= dice << 13, dice ^= dice >> 17, dice ^= dice << 5;
	return (dice >> 8) * (1.f / 16777216.f);
}

demo::t_colors demo::colors() { return colors_of(style::general::main_color, traits(garden.seed).spread); }

void demo::plant(int seed, t_vec2 from) {
	const t_traits next = traits(clamp(seed, 1, seed_count));
	garden.seed = next.seed;
	garden.grown = accessibility::less_motion ? 1.f : 0.f;
	garden.burning = false;
	garden.heat = next.heat;
	garden.color = t_color::hsv(next.hue, 0.58f, 1.f).value;
	if (accessibility::less_motion)
		style::general::main_color = garden.color;
	burst(from, 160, 420.f);
	shake(from);
}

void demo::plant_any(t_vec2 from) { plant(1 + (int)(roll() * (seed_count - 1)), from); }

void demo::burn() {
	garden.burning = true;
	garden.flash = 1.f;
}

void demo::ember(t_vec2 from, t_vec2 speed, float size, float life) {
	if (garden.embers.size() < most_embers && !accessibility::less_motion && !core::trial)
		garden.embers.push_back({ from, speed * style::scale, 0.f, life, size * style::scale, roll() });
}

void demo::burst(t_vec2 from, int count, float speed) {
	for (int i = 0; i < count; i++) {
		const float angle = roll(0.f, 2.f * pi), fast = speed * sqrtf(roll()) * roll(0.4f, 1.f);
		ember(from, t_vec2(cosf(angle), sinf(angle)) * fast, roll(2.f, 6.f), roll(0.6f, 1.8f));
	}
}

void demo::grow() {
	const float step = garden.step;
	if (core::trial)
		return;
	if (garden.color.w > 0.f) { // the accent goes there on the shortest way, in light and not in hue
		t_vec4& color = style::general::main_color.value;
		color = lerp(color, garden.color, step > 0.f ? 1.f - expf(-5.f * step) : 1.f);
		if (length_squared(t_vec4(color.x - garden.color.x, color.y - garden.color.y, color.z - garden.color.z, 0.f)) < 0.00001f)
			color = garden.color, garden.color.w = 0.f;
	}
	if (garden.burning) {
		garden.grown -= step * 0.55f;
		if (garden.grown <= 0.f || accessibility::less_motion)
			garden.burning = false, garden.grown = accessibility::less_motion ? 1.f : 0.f;
	}
	else
		garden.grown = smaller(garden.grown + step * 0.5f, 1.f);
	garden.flash *= expf(-2.2f * step);
	garden.turn += (garden.spin + garden.turning) * step;
	garden.turning *= expf(-1.8f * step);

	size_t left = 0;
	for (t_ember& ember : garden.embers) {
		ember.age += step;
		if (ember.age >= ember.life)
			continue;
		const float sway = sinf(ember.warm * 40.f + ember.age * 3.f + ember.pos.y * 0.02f);
		ember.speed.x += (sway * 60.f * garden.wind * style::scale - ember.speed.x * 1.6f) * step;
		ember.speed.y += (-90.f * style::scale - ember.speed.y * 1.6f) * step; // what's hot goes up
		ember.pos = ember.pos + ember.speed * step;
		garden.embers[left++] = ember;
	}
	garden.embers.resize(left);
}

void demo::draw_embers(t_drawlist* drawlist) {
	if (garden.embers.empty())
		return;
	const t_colors of = colors();
	t_brush brush(drawlist);
	for (const t_ember& ember : garden.embers) {
		const float at = ember.age / ember.life, bright = smaller(at * 8.f, 1.f) * (1.f - at) * (0.7f + 0.3f * sinf(ember.age * 23.f + ember.warm * 50.f));
		t_vec4 color = lerp(of.tip.value, of.middle.value, saturate(at * 1.4f + ember.warm * 0.3f));
		color.w = bright;
		brush.dot(ember.pos, ember.size * (1.f - at * 0.5f), t_color(color));
	}
}
