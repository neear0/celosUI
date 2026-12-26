#include "garden.h"
#include "glow.h"

using namespace celosia;

// sparks that form whatever is typed. each of them is moved here and drawn again in every frame, by one thread and with a
// handful of draw calls

namespace {
	struct t_spark { t_vec2 pos, speed, goal; float own; }; // own: what tells it from the others, 0 to 1
	enum e_shape { words, galaxy, heart, shape_count };
}
static constexpr const char* shape_names[] = { "Words", "Galaxy", "Heart" };
static constexpr int most = 100000;

static struct {
	std::vector<t_spark> all;
	std::string text = "CELOSIA", formed;
	int shape = words, formed_shape = -1;
	float many = 30000.f;
	t_vec2 formed_size;
	bool formed_mirrored = false;
	float beat = 0.f;
	std::string told;
	int told_many = 0;
} swarm;
static const ui::t_kept kept(swarm);

static void form(const t_rect& sky) { // where each of them belongs
	using demo::roll;
	const t_vec2 middle = sky.center();
	if (swarm.shape == words) {
		const std::string& text = swarm.text.empty() ? swarm.formed : swarm.text;
		const auto mask = resources::fonts::mask(text, demo::big(150.f / style::scale)); // it's only a shape, the sparks have the size
		std::vector<int> inside;
		for (int i = 0; i < (int)mask.covered.size(); i++)
			if (mask.covered[i] > 110)
				inside.push_back(i);
		if (inside.empty())
			return;
		const float size = smaller(sky.width() * 0.9f / mask.width, sky.height() * 0.62f / mask.height);
		for (t_spark& spark : swarm.all) {
			const int at = inside[(size_t)(roll() * inside.size()) % inside.size()];
			const int across = ui::right_to_left ? mask.width - 1 - at % mask.width : at % mask.width; // letters aren't mirrored with the window
			spark.goal = middle + t_vec2((across + roll() - mask.width * 0.5f) * size, (at / mask.width + roll() - mask.height * 0.5f) * size);
		}
	}
	else if (swarm.shape == heart)
		for (t_spark& spark : swarm.all) {
			const float angle = roll(0.f, 2.f * pi), size = smaller(sky.width(), sky.height()) * 0.027f * powf(roll(), 0.3f), s = sinf(angle);
			spark.goal = middle + t_vec2(16.f * s * s * s, -(13.f * cosf(angle) - 5.f * cosf(2.f * angle) - 2.f * cosf(3.f * angle) - cosf(4.f * angle)) - 1.f) * size;
		}
	else
		for (t_spark& spark : swarm.all) { // an angle and how far out it is, it goes around from there
			const float out = powf(spark.own, 0.62f);
			const int arm = (int)(roll() * 3.f);
			spark.goal = t_vec2(arm * 2.f * pi / 3.f + out * 4.6f + (roll() + roll() - 1.f) * (0.75f - 0.35f * out), out);
		}
}

static void move(const t_rect& sky, t_vec2 mouse, bool pulls) {
	const float step = demo::garden.step;
	if (step <= 0.f) {
		if (accessibility::less_motion) // they're there at once
			for (t_spark& spark : swarm.all)
				if (swarm.shape != galaxy)
					spark.pos = spark.goal;
		return;
	}
	const float reach = 95.f * style::scale, reach_squared = reach * reach, time = (float)fmod(demo::now(), 6283.18);
	const t_vec2 middle = sky.center();
	const float across = smaller(sky.width() * 0.46f, sky.height() * 0.95f), beat = 1.f + 0.05f * powf(0.5f + 0.5f * sinf(time * 5.f), 6.f);
	const float slows = expf(-4.2f * step);
	for (t_spark& spark : swarm.all) {
		t_vec2 goal = spark.goal;
		if (swarm.shape == galaxy) {
			const float angle = spark.goal.x + time * 0.16f / (0.25f + spark.goal.y), out = spark.goal.y * across;
			const float x = cosf(angle) * out, y = sinf(angle) * out;
			goal = middle + t_vec2(x * 0.95f + y * 0.2f, y * 0.42f - x * 0.24f);
		}
		else if (swarm.shape == heart)
			goal = middle + (goal - middle) * beat;
		const float eager = 9.f + 26.f * spark.own;
		t_vec2 force = (goal - spark.pos) * eager;
		const t_vec2 away = spark.pos - mouse;
		if (const float near_it = length_squared(away); near_it < reach_squared) {
			const float hard = (1.f - near_it / reach_squared) * (pulls ? -9000.f : 14000.f) * style::scale / (sqrtf(near_it) + 6.f);
			force = force + (away + t_vec2(-away.y, away.x) * 0.7f) * hard; // around it too
		}
		spark.speed = (spark.speed + force * step) * slows;
		spark.pos = spark.pos + spark.speed * step;
	}
}

void demo::sparks(const t_rect& room) {
	const float scale = style::scale;
	const t_rect sky(room.min, t_vec2(room.max.x, room.max.y - 150.f * scale));
	garden.light_place = t_vec2(sky.center().x / ui::size.x, sky.center().y / ui::size.y);
	const t_vec2 mouse = input::mouse_pos();
	bool hovered = false, held = false;
	const t_id id = core::id("##sky");
	core::set_cursor(sky.min);
	core::layout(sky.size());
	if (core::add(sky, id, core::item_no_focus))
		core::button(sky, id, &hovered, &held, core::item_no_focus);
	accessibility::item(accessibility::e_role::image, "Sparks", { .value = swarm.shape == words ? swarm.text.c_str() : shape_names[swarm.shape] });

	if (!core::trial) {
		const int many = clamp((int)swarm.many, 1000, most);
		const bool more = many != (int)swarm.all.size();
		while ((int)swarm.all.size() < many) {
			const t_vec2 from = sky.min + t_vec2(roll(), roll()) * sky.size();
			swarm.all.push_back({ from, t_vec2(0.f, 0.f), from, roll() });
		}
		swarm.all.resize(many);
		if (more || swarm.formed_mirrored != ui::right_to_left || swarm.formed != swarm.text || swarm.formed_shape != swarm.shape || swarm.formed_size.x != sky.width() || swarm.formed_size.y != sky.height()) {
			form(sky);
			if (!swarm.text.empty())
				swarm.formed = swarm.text;
			swarm.formed_shape = swarm.shape;
			swarm.formed_size = sky.size();
			swarm.formed_mirrored = ui::right_to_left;
		}
		if (hovered && input::mouse_clicks(input::left) == 2) { // all of them fly off
			for (t_spark& spark : swarm.all) {
				const t_vec2 away = spark.pos - mouse;
				spark.speed = spark.speed + away * ((2600.f * scale * (0.3f + spark.own)) / (sqrtf(length_squared(away)) + 40.f * scale));
			}
			shake(mouse);
		}
		move(sky, hovered || held ? mouse : t_vec2(-FLT_MAX, -FLT_MAX), held);
	}

	{ // their colors go from the root to the tip across the sky, the fast ones are brighter
		constexpr int shades = 64;
		t_rgba table[2][shades];
		const t_colors of = colors();
		for (int i = 0; i < shades; i++) {
			const float at = 0.25f + 0.75f * i / (shades - 1);
			t_vec4 color = at < 0.5f ? lerp(of.root.value, of.middle.value, at * 2.f) : lerp(of.middle.value, of.tip.value, at * 2.f - 1.f);
			color.w = 0.75f;
			table[0][i] = t_color(color);
			color = lerp(color, style::t_tone(style::tones::text).get(), 0.45f);
			color.w = 1.f;
			table[1][i] = t_color(color);
		}
		const float size = 2.3f * scale * lerp(1.3f, 0.85f, swarm.many / most), fast = 320.f * scale;
		const float left = sky.min.x, by = shades / larger(sky.width(), 1.f);
		t_brush brush(core::drawlist());
		for (const t_spark& spark : swarm.all) {
			const int shade = clamp((int)((spark.pos.x - left) * by + (spark.own - 0.5f) * 14.f), 0, shades - 1);
			brush.dot(spark.pos, size * (0.7f + 0.7f * spark.own), table[length_squared(spark.speed) > fast * fast][shade]);
		}
	}
	moves();

	begin_panel("Sparks", t_rect(room.min.x + 16.f * scale, room.max.y - 134.f * scale, room.max.x - 6.f * scale, room.max.y - 6.f * scale));
	layout::row({ layout::grow(1.4f), layout::fixed(250.f), layout::grow(1.f) },
		[&] {
			if (widgets::text_box("##text", &swarm.text, { .hint = "Type something", .max_length = 24 }).changed)
				swarm.shape = words;
			accessibility::name("What they form");
		},
		[&] { widgets::segmented("##shape", &swarm.shape, shape_names, count(shape_names)); },
		[&] { widgets::slider_float("##many", &swarm.many, 1000.f, (float)most, ""); accessibility::name("How many"); });
	if (const int many = (int)swarm.all.size(); swarm.told_many != many) {
		swarm.told_many = many;
		char text[160];
		snprintf(text, sizeof(text), "%d,%03d sparks, each one moved and drawn again in every frame. The mouse scares them, holding it down pulls them in, and a double click blows them apart.", many / 1000, many % 1000);
		swarm.told = text;
	}
	core::layout(t_vec2(0.f, 2.f * scale));
	faint(swarm.told.c_str());
	end_panel();
}
