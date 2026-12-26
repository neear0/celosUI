#include "garden.h"
#include "glow.h"

using namespace celosia;

// the flower. it's turned by pulling at it, leans away from the mouse, and can be set on fire

static struct {
	t_vec2 mouse, push; // the flower follows the mouse a bit later
	t_vec2 pressed;     // where the button went down
	bool moved = false;
	std::string name, facts;
	int named = 0;
} hand;
static const ui::t_kept kept(hand);

static void stage(const t_rect& room, t_vec2 foot, float height) {
	using namespace demo;
	const t_id id = core::id("##flower");
	core::set_cursor(room.min);
	core::layout(room.size());
	const bool visible = core::add(room, id, core::item_no_focus);
	accessibility::item(accessibility::e_role::image, hand.name.c_str(), { .help = "Pull it to turn it" });
	if (!visible)
		return;
	bool hovered = false, held = false;
	core::button(room, id, &hovered, &held, core::item_no_focus);
	const t_vec2 mouse = input::mouse_pos();
	const float step = garden.step;
	if (!core::trial) {
		if (core::activated(id))
			hand.pressed = mouse, hand.moved = false;
		if (held) {
			const float by = mouse.x - hand.mouse.x;
			hand.moved |= length_squared(mouse - hand.pressed) > 16.f * style::scale * style::scale;
			if (hand.moved && step > 0.f) {
				garden.turn += by * 0.008f / style::scale;
				garden.turning = lerp(garden.turning, clamp(by * 0.008f / style::scale / step, -12.f, 12.f), 0.3f);
			}
		}
		if (input::mouse_released(input::left) && hovered && !hand.moved && core::active() == id) { // only a click
			burst(mouse, 90, 380.f);
			shake(mouse, 0.7f);
		}
		const bool in_window = mouse.x > -1.f;
		const t_vec2 way = in_window && step > 0.f && hand.mouse.x > -1.f ? (mouse - hand.mouse) * (1.f / height) : t_vec2(0.f, 0.f);
		hand.push = hand.push * expf(-3.f * step) + way * 0.6f;
		hand.mouse = mouse;
	}
	if (hovered || held)
		ui::cursor = held ? ui::cursor_resize_x : ui::cursor_hand;

	const t_pose pose = {
		.turn = garden.turn, .grown = garden.grown, .wind = garden.wind, .ruffle = garden.ruffle, .fullness = garden.fullness, .time = garden.time,
		.mouse = hovered && !held ? mouse : t_vec2(-FLT_MAX, -FLT_MAX), .push = clamp(hand.push, t_vec2(-0.3f, -0.3f), t_vec2(0.3f, 0.3f)),
		.ground = style::t_tone(style::tones::background).alpha(1.f),
	};
	garden.flower.grow(garden.seed);
	t_colors shown = colors();
	if (const float hot = animations::set(animations::key("hot"), garden.burning ? 1.f : 0.f, 7.f); hot > 0.01f) { // it glows from the tips down
		shown.root = t_color(lerp(shown.root.value, shown.middle.value, hot));
		shown.middle = t_color(lerp(shown.middle.value, t_vec4(1.f, 0.55f, 0.25f, 1.f), hot * 0.8f));
		shown.tip = t_color(lerp(shown.tip.value, t_vec4(1.f, 0.9f, 0.6f, 1.f), hot));
	}
	garden.flower.draw(core::drawlist(), foot, height, shown, pose);

	const std::vector<t_vec2>& tips = garden.flower.tips();
	if (!core::trial && !tips.empty()) {
		const float often = garden.burning ? 2600.f : garden.grown < 1.f ? 240.f : 8.f + 60.f * garden.heat;
		for (garden.to_come += often * step; garden.to_come >= 1.f; garden.to_come -= 1.f)
			ember(tips[(size_t)(roll() * tips.size()) % tips.size()], t_vec2(roll(-30.f, 30.f), garden.burning ? roll(-260.f, -40.f) : roll(-50.f, 0.f)), garden.burning ? roll(4.f, 17.f) : roll(1.5f, 5.f), garden.burning ? roll(0.5f, 1.6f) : roll(1.5f, 4.f));
	}
}

void demo::bloom(const t_rect& room) {
	const float scale = style::scale, panel = 252.f * scale;
	const t_traits of = traits(garden.seed);
	if (hand.named != garden.seed) {
		hand.named = garden.seed;
		hand.name = name_of(of);
		char text[120];
		snprintf(text, sizeof(text), "Seed %d. It gets %.0f cm tall and has %d plumes.", of.seed, of.height, of.plumes);
		hand.facts = text;
	}
	const t_vec2 foot(lerp(room.min.x, room.max.x - panel, 0.6f), ui::size.y + 12.f * scale);
	const float height = (ui::size.y - room.min.y) * 0.965f;
	garden.light_place = t_vec2(foot.x / ui::size.x, 0.42f);
	stage(room, foot, height);
	moves();

	const float left = room.min.x + 26.f * scale, wide = smaller(330.f * scale, room.width() * 0.4f);
	core::set_cursor(t_vec2(left, room.min.y + 20.f * scale));
	const core::t_cell_before before = core::begin_cell(t_rect(left, room.min.y + 20.f * scale, left + wide, room.max.y), false);
	heading(hand.name.c_str(), 62.f, true);
	core::layout(t_vec2(0.f, 6.f * scale));
	faint(hand.facts.c_str());
	core::end_cell(before);

	const float tall = smaller(room.height() - 20.f * scale, 330.f * scale);
	begin_panel("The flower", t_rect(room.max.x - panel - 6.f * scale, room.max.y - tall - 6.f * scale, room.max.x - 6.f * scale, room.max.y - 6.f * scale));
	if (main_button("Grow another") || input::shortcut("G"))
		plant_any(foot - t_vec2(0.f, height * 0.6f));
	widgets::tooltip("One of a million. G does it too");
	{
		const widgets::disabled off(garden.burning || accessibility::less_motion);
		if (widgets::button("Set it on fire", t_vec2(core::room().x, 0.f)) && !garden.burning) {
			burn();
			shake(foot - t_vec2(0.f, height * 0.5f), 0.8f);
		}
	}
	core::layout(t_vec2(0.f, 2.f * scale));
	const auto slider = [&](const char* label, float* value, float from, float to) {
		core::push_id(label);
		layout::row({ layout::fixed(58.f), layout::grow() },
			[&] { widgets::text(label); },
			[&] {
				const style::scoped no_value(style::general::inner_spacing, t_vec2(0.f, 0.f));
				widgets::slider_float("##value", value, from, to, "");
				accessibility::name(label);
			});
		core::pop_id();
	};
	slider("Wind", &garden.wind, 0.f, 4.f);
	slider("Curls", &garden.ruffle, 0.f, 1.6f);
	slider("Hairs", &garden.fullness, 0.05f, 1.f);
	slider("Turning", &garden.spin, -1.5f, 1.5f);
	slider("Sparks", &garden.heat, 0.f, 4.f);
	end_panel();
}
