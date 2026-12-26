#include "garden.h"

using namespace celosia;

// a table with a million flowers. none of them is kept anywhere: a row is worked out from its number when it shows, and so is
// the flower next to it

static struct {
	int picked = 0;
	std::string find, name, facts;
	int told = -1;
	demo::t_flower flower;
	float grown = 1.f;
} packet;
static const ui::t_kept kept(packet);

static void swatch(int seed) {
	const demo::t_traits of = demo::traits(seed);
	const demo::t_colors shown = demo::colors_of(t_color::hsv(of.hue, 0.58f, 1.f), of.spread);
	const float tall = rounded(core::font_size() * 0.55f), wide = 54.f * style::scale;
	const t_vec2 pos = core::cursor() + t_vec2(0.f, rounded((core::font_size() - tall) * 0.5f));
	core::layout(t_vec2(wide, core::font_size()));
	if (!core::add(t_rect(pos, pos + t_vec2(wide, tall)), 0))
		return;
	t_drawlist* const drawlist = core::drawlist();
	const t_vec2 half(pos.x + wide * 0.5f, pos.y + tall);
	drawlist->fill_rect(pos, half, shown.root, shown.middle, shown.middle, shown.root);
	drawlist->fill_rect(t_vec2(half.x, pos.y), pos + t_vec2(wide, tall), shown.middle, shown.tip, shown.tip, shown.middle);
}

void demo::seeds(const t_rect& room) {
	const float scale = style::scale, wide = smaller(330.f * scale, room.width() * 0.36f), split = room.max.x - wide;
	garden.light_place = t_vec2(0.9f, 0.5f);

	render::groupbox::area(t_rect(room.min, t_vec2(split, ui::size.y)));
	render::groupbox::begin("A million flowers", "A row is only worked out while it shows", render::groupbox::fullscreen);
	widgets::text_box("##find", &packet.find, { .hint = "Find one: lucky dragon, 77777, velvet", .width = -FLT_MIN });
	accessibility::name("Find a flower");
	const widgets::t_table_result table = widgets::table("Seeds", seed_count, {
		{ "Seed", [](const int& row) { return row + 1; }, { .width = layout::fixed(76.f), .faint = true, .key = true } },
		{ "Name", [](const int& row) { return name_of(traits(row + 1)); }, { .width = layout::grow(2.f, 120.f) } },
		{ "Colors", [](const int& row) { swatch(row + 1); }, { .by = [](const int& row) { return traits(row + 1).hue; }, .width = layout::fixed(76.f) } },
		{ "Height", [](const int& row) { return traits(row + 1).height; }, { .width = layout::fixed(78.f), .digits = 0, .unit = " cm" } },
		{ "Plumes", [](const int& row) { return traits(row + 1).plumes; }, { .width = layout::fixed(72.f) } },
		{ "Sparks", [](const int& row) { return traits(row + 1).heat * 100.f; }, { .width = layout::fixed(72.f), .digits = 0, .unit = " %" } },
	}, { .picked = &packet.picked, .find = packet.find, .version = 1, .empty = "Nobody grows that one yet" });
	render::groupbox::end();

	const t_rect side(split + 2.f * scale, room.min.y + style::frame::size_padding.y, room.max.x, ui::size.y - style::frame::size_padding.y);
	const auto plant_picked = [&] {
		if (packet.picked >= 0)
			plant(packet.picked + 1, t_vec2(side.center().x, side.min.y + side.height() * 0.4f)), go_to(pages[0]);
	};
	if (table.opened >= 0) {
		packet.picked = table.opened;
		plant_picked();
	}

	begin_panel("The one that's picked", side);
	if (packet.picked >= 0) {
		const t_traits of = traits(packet.picked + 1);
		if (packet.told != packet.picked) {
			packet.told = packet.picked;
			packet.name = name_of(of);
			char text[160];
			snprintf(text, sizeof(text), "Seed %d. %.0f cm tall with %d plumes, and it %s.", of.seed, of.height, of.plumes,
				of.heat > 0.8f ? "really shouldn't be kept indoors" : of.heat > 0.5f ? "throws sparks at strangers" : of.heat > 0.2f ? "glows when it's looked at" : "is as calm as fire gets");
			packet.facts = text;
			packet.grown = accessibility::less_motion ? 1.f : 0.f;
		}
		if (!core::trial)
			packet.grown = smaller(packet.grown + step() * 1.1f, 1.f);
		const float below = 190.f * scale, tall = larger(core::available().y - below, 60.f * scale);
		const t_vec2 pos = core::cursor(), size(core::room().x, tall);
		core::layout(size);
		if (core::add(t_rect(pos, pos + size), 0)) {
			packet.flower.grow(of.seed);
			packet.flower.draw(core::drawlist(), pos + t_vec2(size.x * 0.5f, tall), tall * (0.62f + 0.36f * of.height / 120.f), colors_of(t_color::hsv(of.hue, 0.58f, 1.f), of.spread),
				{ .turn = (float)now() * 0.4f, .grown = packet.grown, .wind = 0.8f, .fullness = 0.42f, .time = now(), .ground = style::t_tone(style::tones::panel).alpha(1.f) });
			moves();
		}
		accessibility::item(accessibility::e_role::image, packet.name.c_str());
		heading(packet.name.c_str(), 27.f);
		faint(packet.facts.c_str());
		core::layout(t_vec2(0.f, 4.f * scale));
		if (main_button("Plant it"))
			plant_picked();
	}
	if (widgets::button("Close your eyes and pick", t_vec2(core::room().x, 0.f)))
		packet.picked = (int)(roll() * (seed_count - 1));
	end_panel();
}
