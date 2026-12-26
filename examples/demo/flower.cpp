#include "flower.h"
#include "glow.h"

#include <algorithm>

using namespace celosia;

namespace {
	struct t_dice { // the same numbers for the same seed, on every computer
		uint32_t state;
		explicit t_dice(uint32_t seed) : state(seed * 2654435769u ^ 0x5bd1e995u) { next(), next(); }
		uint32_t next() {
			state += 0x9E3779B9u;
			uint32_t x = state;
			x = (x ^ x >> 16) * 0x85EBCA6Bu;
			x = (x ^ x >> 13) * 0xC2B2AE35u;
			return x ^ x >> 16;
		}
		float roll() { return (next() >> 8) * (1.f / 16777216.f); } // 0 to 1
		float roll(float from, float to) { return from + (to - from) * roll(); }
		int pick(int count) { return (int)(next() % (uint32_t)count); }
	};

	demo::t_vec3 operator+(const demo::t_vec3& a, const demo::t_vec3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	demo::t_vec3 operator*(const demo::t_vec3& a, float b) { return { a.x * b, a.y * b, a.z * b }; }
}

static constexpr const char* first_names[] = { "Velvet", "Electric", "Midnight", "Wild", "Holy", "Reckless", "Honey", "Neon", "Savage", "Cosmic", "Lucky", "Burning", "Feral", "Royal", "Sleepless", "Molten", "Paper", "Tender", "Thunder", "Sugar", "Gentle", "Loud", "Crooked", "Golden" };
static constexpr const char* second_names[] = { "Ember", "Riot", "Lantern", "Comet", "Tiger", "Choir", "Matador", "Bonfire", "Phoenix", "Disco", "Dragon", "Flamingo", "Torch", "Carnival", "Vesuvius", "Peacock", "Trumpet", "Habanero", "Siren", "Meteor", "Rocket", "Fever", "Oracle", "Pepper" };

demo::t_traits demo::traits(int seed) {
	t_dice dice((uint32_t)seed);
	t_traits out;
	out.seed = seed;
	out.hue = dice.roll();
	out.spread = dice.roll(0.1f, 0.34f) * (dice.pick(3) ? 1.f : -1.f);
	out.height = 20.f + 100.f * dice.roll() * dice.roll();
	out.heat = dice.roll();
	out.plumes = 3 + dice.pick(9);
	out.name[0] = dice.pick(count(first_names));
	out.name[1] = dice.pick(count(second_names));
	if (seed == 1) // the one it starts with
		out = { seed, 0.752f, 0.27f, 86.f, 0.8f, 9, { 0, 0 } };
	return out;
}

std::string demo::name_of(const t_traits& traits) { return std::string(first_names[traits.name[0]]) + " " + second_names[traits.name[1]]; }

demo::t_colors demo::colors_of(const t_color& middle, float spread) {
	float h, s, v;
	to_hsv(middle.value.x, middle.value.y, middle.value.z, h, s, v);
	const auto around = [](float hue) { return hue - floorf(hue); };
	return { t_color::hsv(around(h - spread * 0.35f), smaller(s * 1.35f, 1.f), v * 0.3f), t_color::hsv(h, smaller(s * 1.2f, 1.f), v), t_color::hsv(around(h + spread), clamp(s * 1.1f, 0.3f, 0.78f), 1.f) };
}

void demo::t_flower::grow(int seed) {
	if (seed == planted)
		return;
	planted = seed;
	const t_traits from = traits(seed);
	t_dice dice((uint32_t)seed ^ 0xCE105u);
	plumes.clear(), branches.clear(), twigs.clear(), leaves.clear(), tip_places.clear();
	stem_bend = dice.roll(-0.05f, 0.05f);

	const float golden = 2.39996f; // the angle between one and the next that spreads them evenly, plants do that too
	plumes.push_back({ 0.4f, dice.roll(0.f, 6.28f), 0.05f, 0.62f, dice.roll(0.13f, 0.18f), dice.roll(0.f, 6.28f) });
	for (int i = 1; i < from.plumes; i++) {
		const float up = (i - 1.f) / larger(from.plumes - 2.f, 1.f); // the lower ones reach out further
		plumes.push_back({ 0.24f + 0.2f * up, golden * i + dice.roll(-0.3f, 0.3f), 0.95f - 0.4f * up + dice.roll(-0.12f, 0.12f), dice.roll(0.3f, 0.42f), dice.roll(0.06f, 0.09f), dice.roll(0.f, 6.28f) });
	}

	for (int p = 0; p < (int)plumes.size(); p++) {
		const t_plume& plume = plumes[p];
		const int count = p == 0 ? 330 : 130, each = p == 0 ? 24 : 15;
		for (int i = 0; i < count; i++) {
			const float at = (i + dice.roll()) / count;
			const float shape = powf(1.f - at, 0.72f) * (1.f - expf(-9.f * (at + 0.03f))) * 1.25f; // a flame: round at the bottom and pointed at the top
			t_branch branch = { p, at, golden * i, plume.width * shape * dice.roll(0.72f, 1.2f) + 0.008f, lerp(0.45f, 1.25f, at) + dice.roll(-0.2f, 0.2f), dice.roll(0.f, 6.28f), (int)twigs.size(), each };
			for (int t = 0; t < each; t++) {
				const float along = (t + dice.roll()) / each;
				twigs.push_back({ along, dice.roll(0.22f, 0.5f) * (1.2f - 0.65f * along), t % 2 ? 1.f : -1.f, dice.roll(0.3f, 1.1f), dice.roll(-0.12f, 0.12f) });
			}
			branches.push_back(branch);
		}
	}
	for (int i = 0; i < 11; i++)
		leaves.push_back({ 0.05f + 0.033f * i, golden * i + 1.f, dice.roll(0.13f, 0.24f) * (1.1f - 0.05f * i), dice.roll(0.024f, 0.036f), dice.roll(0.5f, 1.2f) });
}

static constexpr int shades = 64, depths = 12;

static t_color mixed(const demo::t_colors& colors, float at) {
	return at < 0.5f ? lerp(colors.root.value, colors.middle.value, at * 2.f) : lerp(colors.middle.value, colors.tip.value, at * 2.f - 1.f);
}

void demo::t_flower::draw(t_drawlist* drawlist, t_vec2 foot, float height, const t_colors& colors, const t_pose& pose) {
	const float time = (float)fmod(pose.time, 6283.18);
	const auto ease = [](float x) { x = saturate(x); return x * x * (3.f - 2.f * x); };
	const float stem_grown = ease(pose.grown * 1.8f);

	// how far the wind has something at that height, in heights
	const auto wind = [&](float up, float phase) {
		return pose.wind * up * up * (0.035f * sinf(time * 0.9f + phase * 0.15f) + 0.018f * sinf(time * 2.3f + up * 3.f + phase));
	};
	const float reach = height * 0.17f, reach_inverse = 1.f / (reach * reach);
	const auto to_window = [&](const t_vec3& at, float moved) { return t_vec2(foot.x + (at.x + moved) * height, foot.y - at.y * height); };
	const auto pushed = [&](const t_vec2& at) { // away from the mouse, the more the closer it is
		const t_vec2 away = at - pose.mouse;
		const float near_it = expf(-length_squared(away) * reach_inverse);
		return near_it < 0.01f ? t_vec2(0.f, 0.f) : (away * 0.35f + pose.push * height) * near_it;
	};
	const auto stem = [&](float up) { return t_vec3{ stem_bend * sinf(up * 5.f), up, 0.f }; };

	const float hair = larger(height * 0.0012f, 0.75f);

	// the colors, from the root to the tips and from the back to the front
	t_rgba table[depths][shades];
	for (int d = 0; d < depths; d++)
		for (int i = 0; i < shades; i++) {
			const float front = (d + 0.5f) / depths;
			t_vec4 color = lerp(pose.ground.value, mixed(colors, (float)i / (shades - 1)).value, 0.38f + 0.62f * front);
			color.w = 0.55f + 0.4f * front;
			table[d][i] = t_color(color);
		}

	// the stem and its leaves, in a green that has some of the flower's root in it
	const t_vec4 green = lerp(t_vec4(0.1f, 0.24f, 0.15f, 1.f), colors.root.value, 0.4f);
	const t_rgba dark = t_color(lerp(green, pose.ground.value, 0.55f)), lit = t_color(lerp(green, colors.middle.value, 0.16f));
	const auto stem_at = [&](float up) { const t_vec3 at = stem(up); return to_window(at, wind(at.y, 0.f)); };
	const auto draw_leaves = [&](bool in_front) {
		for (const t_leaf& leaf : leaves) {
			const float angle = leaf.angle + pose.turn, c = cosf(angle), s = sinf(angle);
			const float grown = ease(pose.grown * 3.f - leaf.at * 3.f);
			if ((s > 0.f) != in_front || grown <= 0.f)
				continue;
			const t_vec3 from = stem(leaf.at * stem_grown);
			constexpr int steps = 18;
			t_vec2 middle[steps + 1];
			for (int i = 0; i <= steps; i++) {
				const float u = (float)i / steps, out = leaf.length * grown * u;
				const t_vec3 at = from + t_vec3{ c * out, out * (0.75f - leaf.droop * u) , s * out };
				middle[i] = to_window(at, wind(at.y + u * 0.35f, leaf.angle));
				middle[i] = middle[i] + pushed(middle[i]) * u;
			}
			t_rgba at_tip = dark;
			for (int half = 0; half < 2; half++) {
				t_vec2 outline[steps + 1];
				for (int i = 0; i <= steps; i++) {
					const float u = (float)i / steps;
					const t_vec2 way = middle[larger(i, 1)] - middle[larger(i, 1) - 1];
					const float length = larger(sqrtf(length_squared(way)), 0.001f);
					const float wide = leaf.width * grown * height * powf(sinf(pi * powf(u, 0.75f)), 0.9f) * (half ? 1.f : -1.f);
					outline[i] = middle[i] + (t_vec2(-s, 0.f) + t_vec2(-way.y, way.x) * (0.5f * c / length)) * wide + t_vec2(0.f, 0.55f * fabsf(s * wide) * sinf(pi * u)); // its width as it's seen from here, its sides hang down a little
				}
				const t_rgba near_stem = !in_front ? dark : half ? lit : (t_rgba)t_color(lerp(t_color(lit).value, t_color(dark).value, 0.4f));
				at_tip = t_color(lerp(t_color(near_stem).value, colors.middle.value, in_front ? 0.4f : 0.12f));
				const t_drawlist::t_room room = drawlist->reserve(steps * 6, (steps + 1) * 2);
				for (int i = 0; i <= steps; i++) {
					const t_rgba color = t_color(lerp(t_color(near_stem).value, t_color(at_tip).value, (float)i / steps));
					room.vertices[i * 2] = { middle[i], drawlist->white_pixel(), color };
					room.vertices[i * 2 + 1] = { outline[i], drawlist->white_pixel(), color };
				}
				t_index* index = room.indices;
				for (int i = 0; i < steps; i++)
					for (const int k : { 0, 1, 3, 0, 3, 2 })
						*index++ = (t_index)(room.first + i * 2 + k);
				drawlist->polyline(outline, steps + 1, at_tip, larger(1.f, hair)); // smooths the edge
			}
			drawlist->polyline(middle, steps + 1, t_color(lerp(t_color(at_tip).value, colors.tip.value, 0.25f)), larger(1.f, hair));
		}
	};
	draw_leaves(false);

	// stems. what's in front of what is found per branch, there are too many hairs for that
	const auto stroke = [&](const t_vec2* points, int count, float width) {
		drawlist->polyline(points, count, dark, larger(width * height, 1.5f));
		drawlist->polyline(points, count, lit, larger(width * height * 0.4f, 1.f));
	};
	constexpr int parts = 16;
	t_vec2 line[parts + 1];
	const float top = 0.46f * stem_grown;
	for (int i = 0; i <= parts; i++)
		line[i] = stem_at(top * i / parts);

	axes.clear();
	for (const t_plume& plume : plumes) {
		const float angle = plume.angle + pose.turn;
		axes.push_back({ stem(plume.foot * stem_grown), cosf(angle), sinf(angle), plume.lean, plume.length * ease(pose.grown * 1.5f - 0.3f) });
	}
	const auto on_axis = [&](const t_axis& axis, float at) { // leans out first and goes up after that
		const float out = axis.lean * (at - 0.45f * at * at) * axis.length;
		return axis.from + t_vec3{ axis.x * out, at * axis.length * (1.f - 0.3f * axis.lean * (1.f - at)), axis.z * out };
	};
	for (size_t p = 1; p < plumes.size(); p++) {
		t_vec2 side[6];
		for (int i = 0; i < 6; i++) {
			const t_vec3 at = on_axis(axes[p], i * 0.05f);
			side[i] = to_window(at, wind(at.y, plumes[p].phase));
		}
		stroke(side, 6, 0.007f);
	}
	stroke(line, parts + 1, 0.016f);

	placed.clear();
	for (int i = 0; i < (int)branches.size(); i++)
		placed.push_back({ i, axes[branches[i].plume].from.z + on_axis(axes[branches[i].plume], branches[i].at).z + sinf(branches[i].angle + pose.turn) * branches[i].length });
	std::sort(placed.begin(), placed.end(), [](const t_placed& a, const t_placed& b) { return a.depth < b.depth; });

	tip_places.clear();
	{
		t_brush brush(drawlist);
		for (const t_placed& next : placed) {
			const t_branch& branch = branches[next.branch];
			const t_plume& plume = plumes[branch.plume];
			const float grown = ease(pose.grown * 2.3f - 0.75f - branch.at * 0.5f);
			if (grown <= 0.f)
				continue;
			const float angle = branch.angle + pose.turn * 1.f, c = cosf(angle), s = sinf(angle);
			const t_vec3 from = on_axis(axes[branch.plume], branch.at);
			const float length = branch.length * grown, curl = 0.55f * pose.ruffle;
			const float flutter = pose.wind * 0.012f * sinf(time * 3.1f + branch.phase + branch.at * 6.f);
			const float moved = wind(from.y, plume.phase);
			const float lift = sinf(branch.lift), out = cosf(branch.lift);
			const auto along = [&](float u) { return from + t_vec3{ c * out * length * u, length * (lift * u + curl * u * u * 0.6f), s * out * length * u }; };
			const t_vec2 push = pushed(to_window(from, moved));
			const auto show = [&](const t_vec3& at, float u) { return to_window(at, moved + flutter * u) + push * (0.6f + 0.4f * u); };

			const float front = clamp(0.5f + s * 0.5f, 0.f, 0.999f);
			const t_rgba* const color = table[(int)(front * depths)];
			const auto shade = [&](float at) { return color[clamp((int)(at * shades), 0, shades - 1)]; };
			const float low = -0.12f + 0.62f * branch.at; // at the axis

			const t_vec3 end = along(1.f);
			brush.hair({ show(from, 0.f), show(along(0.5f), 0.5f), show(end, 1.f) }, hair * 1.3f, hair * 0.5f, { shade(low), shade(low + 0.18f), shade(low + 0.45f) });

			const int each = clamp((int)(branch.count * pose.fullness + 0.5f), 0, branch.count);
			for (int t = 0; t < each; t++) {
				const t_twig& twig = twigs[branch.first + (int)((long long)t * branch.count / each)];
				const float size = twig.length * length;
				const t_vec3 start = along(twig.at);
				const t_vec3 way = { (c * 0.75f - s * twig.side * 0.8f) * size, twig.lift * size * 0.7f, (s * 0.75f + c * twig.side * 0.8f) * size };
				const float bent = size * (0.35f + 0.5f * pose.ruffle);
				const t_vec3 half = start + way * 0.55f, tip = start + way * (1.f - 0.18f * pose.ruffle) + t_vec3{ 0.f, bent * 0.6f, 0.f };
				const float base = low + 0.3f * twig.at + twig.shade * 0.6f;
				const t_vec2 at = show(tip, twig.at + 0.3f);
				brush.hair({ show(start, twig.at), show(half, twig.at + 0.15f), at }, hair, hair * 0.45f, { shade(base), shade(base + 0.16f), shade(base + 0.46f + twig.shade * 2.5f) });
				if (t == each - 1 && front > 0.3f) {
					if (next.branch % 3 == 0)
						tip_places.push_back(at);
					const float twinkle = 0.5f + 0.5f * sinf(time * 2.f + branch.phase * 7.f);
					brush.dot(at, hair * (2.f + 2.5f * twinkle), (color[shades - 1] & 0x00FFFFFFu) | (t_rgba)(90.f + 160.f * twinkle) << 24);
				}
			}
		}
	}
	draw_leaves(true);
}
