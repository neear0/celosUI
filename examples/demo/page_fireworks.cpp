#include "garden.h"
#include "glow.h"

using namespace celosia;

// fireworks that are played like a drum machine: a row for each kind, sixteen steps that go around, and where a step is in
// its row is where it goes off in the sky

namespace {
	enum e_shell { peony, ring, willow, heart, crackle, shell_count };
	struct t_rocket { t_vec2 pos, speed; float fuse; int shell; float shade; std::string text; };
	struct t_bit { t_vec2 pos, speed; float age, life, size, slows, falls; t_rgba color; bool crackles; };
	constexpr int steps = 16, water_from_bottom = 18;
	constexpr size_t most_bits = 40000;
}
static constexpr const char* shell_names[] = { "Peony", "Ring", "Willow", "Heart", "Crackle" };

static struct {
	bool on[shell_count][steps] = {
		{ 1,0,0,0, 0,0,0,0, 1,0,0,0, 0,0,0,0 },
		{ 0,0,0,0, 1,0,0,0, 0,0,0,0, 1,0,0,0 },
		{ 0,0,1,0, 0,0,0,0, 0,0,0,0, 0,0,1,0 },
		{ 0,0,0,0, 0,0,0,1, 0,0,0,0, 0,0,0,0 },
		{ 0,0,0,0, 0,0,1,0, 0,0,1,1, 0,0,0,0 },
	};
	bool plays = true, paints = false, paint_with = false;
	float tempo = 108.f, size = 1.f;
	double beat = 0.0; // in steps
	int last = -1;
	std::string text = "HELLO";
	std::vector<t_rocket> rockets;
	std::vector<t_bit> bits;
	demo::t_flower shore[6];
	std::string names[shell_count][steps];
} show;
static const ui::t_kept kept(show);

static t_color shade_of(int shell) { // each kind has its own part of the flower's colors
	const demo::t_colors of = demo::colors();
	float h, s, v;
	to_hsv(of.middle.value.x, of.middle.value.y, of.middle.value.z, h, s, v);
	const float spread = demo::traits(demo::garden.seed).spread;
	const float at[shell_count] = { 0.f, 1.f, 1.45f, 0.65f, -0.5f };
	h += spread * at[shell];
	return t_color::hsv(h - floorf(h), shell == willow ? 0.45f : 0.62f, 1.f);
}

static void launch(int shell, float across, const t_rect& sky, const std::string& text = {}) {
	using demo::roll;
	const float up = sky.height() * (text.empty() ? roll(0.66f, 0.9f) : 0.66f), fuse = 0.95f; // so all of them are in time
	const t_vec2 from(lerp(sky.min.x, sky.max.x, across), sky.max.y);
	const float pulls = 2.f * up / (fuse * fuse); // it stands still for a moment when it goes off
	show.rockets.push_back({ from, t_vec2(roll(-30.f, 30.f) * style::scale, -pulls * fuse), fuse, shell, pulls, text });
}

static void go_off(const t_rocket& rocket) {
	using demo::roll;
	const float scale = style::scale * show.size;
	const t_vec4 color = shade_of(rocket.shell).value;
	const t_vec4 white(1.f, 1.f, 1.f, 1.f);
	const auto add = [&](t_vec2 speed, float life, float size, float slows, float falls, float bright, bool crackles = false) {
		if (show.bits.size() < most_bits)
			show.bits.push_back({ rocket.pos, speed + rocket.speed * 0.1f, 0.f, life, size * style::scale, slows, falls * style::scale, t_color(lerp(color, white, bright)), crackles });
	};
	demo::garden.flash = larger(demo::garden.flash, 0.5f);
	demo::garden.light_place = t_vec2(rocket.pos.x / ui::size.x, rocket.pos.y / ui::size.y);
	if (!rocket.text.empty()) { // each of its pixels flies to where it belongs
		const auto mask = resources::fonts::mask(rocket.text, demo::big(64.f / style::scale));
		std::vector<int> inside;
		for (int i = 0; i < (int)mask.covered.size(); i++)
			if (mask.covered[i] > 100)
				inside.push_back(i);
		const float size = smaller(6.f * scale, ui::size.x * 0.62f / larger(mask.width, 1));
		for (int i = 0; i < 4200 && !inside.empty(); i++) {
			const int at = inside[(size_t)(roll() * inside.size()) % inside.size()];
			const int across = ui::right_to_left ? mask.width - 1 - at % mask.width : at % mask.width; // letters aren't mirrored with the window
			const t_vec2 to((across + roll() - mask.width * 0.5f) * size, (at / mask.width + roll() - mask.height * 0.5f) * size);
			add(to * 3.4f, roll(2.2f, 3.4f), roll(2.f, 3.4f), 3.4f, 14.f, roll(0.f, 0.6f));
		}
		return;
	}
	add(t_vec2(0.f, 0.f), 0.22f, 30.f, 1.f, 0.f, 0.8f); // the flash
	const float tilt = roll(0.f, pi), flat = roll(0.25f, 0.6f);
	const int many = rocket.shell == willow ? 420 : rocket.shell == ring ? 260 : 520;
	for (int i = 0; i < many; i++) {
		const float angle = roll(0.f, 2.f * pi), c = cosf(angle), s = sinf(angle), high = roll(-1.f, 1.f), out = sqrtf(1.f - high * high); // on a ball
		switch (rocket.shell) {
		case peony:
			add(t_vec2(c * out, high) * (i % 4 ? 430.f : 210.f) * scale * roll(0.92f, 1.05f), roll(1.1f, 1.9f), roll(2.4f, 3.8f), 2.3f, 70.f, i % 4 ? 0.1f : 0.65f);
			break;
		case ring: {
			const t_vec2 at(c, s * flat);
			add(t_vec2(at.x * cosf(tilt) - at.y * sinf(tilt), at.x * sinf(tilt) + at.y * cosf(tilt)) * 480.f * scale * roll(0.97f, 1.03f), roll(1.2f, 1.6f), roll(2.4f, 3.6f), 2.3f, 50.f, 0.15f);
			break;
		}
		case willow:
			add(t_vec2(c * out, high * 0.8f - 0.25f) * 330.f * scale * roll(0.6f, 1.1f), roll(2.4f, 3.8f), roll(2.f, 3.2f), 1.5f, 120.f, 0.35f);
			break;
		case heart: {
			const t_vec2 at(16.f * s * s * s, -(13.f * c - 5.f * cosf(2.f * angle) - 2.f * cosf(3.f * angle) - cosf(4.f * angle)));
			add(at * 24.f * scale * (i % 5 ? 1.f : roll(0.2f, 0.9f)), roll(1.5f, 2.f), roll(2.6f, 3.8f), 2.4f, 40.f, 0.15f);
			break;
		}
		default:
			add(t_vec2(c * out, high) * 360.f * scale * powf(roll(), 0.4f), roll(0.8f, 2.2f), roll(1.8f, 3.f), 2.f, 60.f, 0.5f, true);
		}
	}
}

static void fly(const t_rect& sky) {
	using demo::roll;
	const float step = demo::step();
	if (step <= 0.f || core::trial)
		return;
	if (show.plays) {
		show.beat += step * show.tempo / 60.0 * 4.0;
		if (const int now = (int)fmod(show.beat, steps); now != show.last) {
			show.last = now;
			for (int shell = 0; shell < shell_count; shell++)
				if (show.on[shell][now])
					launch(shell, 0.08f + 0.84f * now / (steps - 1.f), sky);
		}
	}
	for (size_t i = 0; i < show.rockets.size();) {
		t_rocket& rocket = show.rockets[i];
		rocket.fuse -= step;
		rocket.speed.y += rocket.shade * step;
		rocket.pos = rocket.pos + rocket.speed * step;
		if (show.bits.size() < most_bits)
			show.bits.push_back({ rocket.pos, t_vec2(roll(-14.f, 14.f), roll(10.f, 70.f)) * style::scale, 0.f, roll(0.25f, 0.7f), 2.2f * style::scale, 1.f, 60.f, t_color(shade_of(rocket.shell).value), false });
		if (rocket.fuse > 0.f) {
			i++;
			continue;
		}
		go_off(rocket);
		std::swap(rocket, show.rockets.back());
		show.rockets.pop_back();
	}
	size_t left = 0;
	for (t_bit& bit : show.bits) {
		bit.age += step;
		if (bit.age >= bit.life || bit.pos.y > sky.max.y)
			continue;
		bit.speed = bit.speed * expf(-bit.slows * step);
		bit.speed.y += bit.falls * step * (1.f + bit.slows * 0.6f);
		bit.speed.x += demo::garden.wind * 6.f * style::scale * step;
		bit.pos = bit.pos + bit.speed * step;
		show.bits[left++] = bit;
	}
	show.bits.resize(left);
}

static void draw_sky(const t_rect& sky, float water) {
	t_drawlist* const drawlist = core::drawlist();
	const float scale = style::scale;
	const t_rgba ground = style::t_tone(style::tones::background).alpha(1.f);
	{
		demo::t_brush brush(drawlist);
		for (const bool mirrored : { true, false }) // the water shows all of it upside down
			for (const t_bit& bit : show.bits) {
				const float left = 1.f - bit.age / bit.life;
				float bright = smaller(left * 2.2f, 1.f);
				if (bit.crackles)
					bright *= (((int)(bit.age * 26.f + bit.life * 997.f)) * 2654435769u >> 28) > 7 ? 1.f : 0.15f;
				t_vec2 pos = bit.pos, tail = bit.pos - bit.speed * smaller(0.1f, bit.age); // no longer than it flew so far
				if (mirrored) {
					const auto turn = [&](t_vec2& at) {
						const float deep = (sky.max.y - at.y) * water / sky.height();
						at = t_vec2(at.x + sinf(deep * 0.5f / scale + (float)demo::now() * 2.f) * 3.f * scale, sky.max.y + deep);
					};
					turn(pos), turn(tail);
					bright *= 0.4f;
				}
				const t_rgba color = (bit.color & 0x00FFFFFFu) | (t_rgba)(bright * 255.f) << 24, faded = bit.color & 0x00FFFFFFu;
				brush.streak(tail, pos, bit.size * 0.38f, faded, color);
				if (!mirrored)
					{
					brush.dot(pos, bit.size * (0.8f + 0.7f * left), color);
					brush.dot(pos, bit.size * 4.5f, (bit.color & 0x00FFFFFFu) | (t_rgba)(bright * 34.f) << 24); // it lights the air
				}
			}
	}
	// flowers at the shore, lit by what goes off
	const demo::t_colors of = demo::colors();
	const float lit = 0.22f + 0.78f * saturate(demo::garden.flash * 1.6f);
	const t_vec4 dark = lerp(t_color(ground).value, of.root.value, 0.3f);
	const demo::t_colors shown = { t_color(lerp(dark, of.root.value, lit)), t_color(lerp(dark, of.middle.value, lit * 0.8f)), t_color(lerp(dark, of.tip.value, lit)) };
	const float at[] = { 0.02f, 0.1f, 0.19f, 0.83f, 0.92f, 0.985f }, tall[] = { 0.42f, 0.3f, 0.2f, 0.24f, 0.37f, 0.46f };
	for (int i = 0; i < count(show.shore); i++) {
		show.shore[i].grow(demo::garden.seed + 7 * i);
		show.shore[i].draw(drawlist, t_vec2(lerp(sky.min.x, sky.max.x, at[i]), sky.max.y + 3.f * scale), sky.height() * tall[i], shown,
			{ .turn = (float)i, .wind = 0.6f + demo::garden.wind, .fullness = 0.14f, .time = demo::now() + i * 3.0, .ground = ground });
	}
	drawlist->fill_rect(t_vec2(sky.min.x, sky.max.y), t_vec2(sky.max.x, sky.max.y + larger(1.f, scale)), style::t_tone(style::tones::accent).alpha(0.25f + 0.4f * demo::garden.flash));
}

static void sequencer() {
	const float scale = style::scale, name = 74.f * scale, room = core::room().x - name, each = room / steps, tall = 24.f * scale;
	if (!input::mouse_down(input::left))
		show.paints = false;
	const float left = core::cursor().x, top = core::cursor().y, now = show.plays || show.last >= 0 ? (float)fmod(show.beat, steps) : -10.f;
	const style::scoped gap(style::general::spacing, t_vec2(0.f, 0.f));
	for (int shell = 0; shell < shell_count; shell++) {
		const t_color color = shade_of(shell);
		const float y = top + shell * (tall + 4.f * scale);
		render::text::draw_aligned(core::drawlist(), t_vec2(left, y), t_vec2(left + name, y + tall), t_vec2(0.f, 0.5f), style::t_tone(style::tones::text).alpha(0.8f), shell_names[shell]);
		for (int i = 0; i < steps; i++) {
			bool& on = show.on[shell][i];
			std::string& label = show.names[shell][i];
			if (label.empty())
				label = std::string(shell_names[shell]) + ", step " + std::to_string(i + 1);
			const t_rect rect(left + name + each * i, y, left + name + each * (i + 1), y + tall);
			const t_id id = core::id(label.c_str());
			const bool visible = core::add(rect, id);
			accessibility::item(accessibility::e_role::toggle, label.c_str(), { .state = on ? accessibility::state_on : 0u });
			if (!visible)
				continue;
			bool hovered = false, held = false;
			const bool pressed = core::button(rect, id, &hovered, &held);
			const t_vec2 mouse = input::mouse_pos();
			if (core::activated(id)) // pulling the mouse on does the same to the others
				show.paints = true, show.paint_with = !on, on = !on;
			else if (show.paints && rect.contains(mouse))
				on = show.paint_with;
			else if (pressed && !input::mouse_released(input::left)) // the keyboard
				on = !on;
			const float lit = animations::set(animations::key("lit", id), on ? 1.f : 0.f, 14.f), over = animations::set(animations::key("over", id), hovered ? 1.f : 0.f, 10.f);
			float since = now - i;
			if (since < 0.f)
				since += steps;
			const float plays = show.plays && since < 4.f ? expf(-since * 1.4f) : 0.f;
			const t_vec2 inset(2.f * scale, 1.f * scale), min = rect.min + inset, max = rect.max - inset;
			const float rounding = 6.f * scale;
			t_drawlist* const drawlist = core::drawlist();
			if (lit > 0.02f && plays > 0.02f)
				effects::glow(drawlist, min, max, t_color(color.value.x, color.value.y, color.value.z, lit * plays), rounding, 16.f * scale);
			drawlist->fill_rect(min, max, style::t_tone(style::tones::text).alpha((i % 8 < 4 ? 0.09f : 0.05f) + 0.08f * over + 0.12f * plays), rounding);
			if (lit > 0.01f) {
				t_vec4 full = lerp(color.value, t_vec4(1.f, 1.f, 1.f, 1.f), plays * 0.6f);
				full.w = lit;
				const t_vec2 less = (max - min) * (0.5f * (1.f - lit));
				drawlist->fill_rect(min + less, max - less, t_color(full), rounding);
			}
		}
	}
	core::set_cursor(t_vec2(left, top) - core::surface()->pos + t_vec2(0.f, (float)core::surface()->scroll));
	core::layout(t_vec2(name + room, (int)shell_count * (tall + 4.f * scale) + 4.f * scale));
}

void demo::fireworks(const t_rect& room) {
	const float scale = style::scale, panel = 236.f * scale;
	const t_rect sky(t_vec2(room.min.x, room.min.y), t_vec2(ui::size.x, room.max.y - panel - (water_from_bottom + 34.f) * scale));
	fly(sky);
	draw_sky(sky, 52.f * scale);
	if (show.plays || !show.bits.empty() || !show.rockets.empty())
		moves();

	const t_id id = core::id("##sky");
	core::set_cursor(sky.min);
	core::layout(sky.size());
	const bool visible = core::add(sky, id, core::item_no_focus);
	accessibility::item(accessibility::e_role::image, "Fireworks", { .help = "A click sends one there" });
	if (visible) {
		bool hovered = false;
		core::button(sky, id, &hovered, nullptr, core::item_no_focus);
		if (core::activated(id) && !core::trial && step() > 0.f)
			go_off({ .pos = input::mouse_pos(), .speed = t_vec2(0.f, 0.f), .fuse = 0.f, .shell = smaller((int)(roll() * (float)shell_count), (int)shell_count - 1), .shade = 0.f });
	}

	begin_panel("The show", t_rect(room.min.x + 16.f * scale, room.max.y - panel - 6.f * scale, room.max.x - 6.f * scale, room.max.y - 6.f * scale));
	layout::row({ layout::fixed(66.f), layout::fixed(108.f), layout::fixed(66.f), layout::grow(1.2f), layout::grow(1.f), layout::fixed(96.f) },
		[&] { if (widgets::button(show.plays ? "Stop###play" : "Play###play") || input::shortcut("P")) show.plays = !show.plays; },
		[&] {
			if (widgets::button("Surprise me"))
				for (auto& row : show.on)
					for (bool& on : row)
						on = roll() < 0.17f;
		},
		[&] { if (widgets::button("Clear")) memset(show.on, 0, sizeof(show.on)); },
		[&] { widgets::slider_float("##tempo", &show.tempo, 50.f, 200.f, "%.0f bpm"); accessibility::name("Tempo"); },
		[&] {
			if (widgets::text_box("##words", &show.text, { .hint = "A word for the sky", .max_length = 14 }).submitted && !show.text.empty())
				launch(peony, 0.5f, sky, show.text);
			accessibility::name("A word for the sky");
		},
		[&] { if (main_button("Write it") && !show.text.empty() && step() > 0.f) launch(peony, 0.5f, sky, show.text); });
	core::layout(t_vec2(0.f, 2.f * scale));
	sequencer();
	end_panel();
}
