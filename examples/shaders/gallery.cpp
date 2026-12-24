#include "gallery.h"
#include "../demo/demo.h" // the picture

#include <shaders/aurora.h>
#include <shaders/dots.h>
#include <shaders/lens.h>
#include <shaders/neon.h>
#include <shaders/relief.h>
#include <shaders/ripple.h>
#include <shaders/shine.h>
#include <shaders/spotlight.h>
#include <shaders/stripes.h>

// what a shader can do in CelosUI: be the background of the window, fill the widgets and text, draw a picture, bend what's behind it.
// save one of the files in shaders/ while a debug build runs and the window shows the change

using namespace celosia;

static t_rect tile(float height) { // room for a shader as wide as the groupbox
	const t_vec2 min = core::cursor(), size(core::available().x - style::general::padding.x, height * style::scale);
	core::layout(size);
	return t_rect(min, min + size);
}

static void widgets_box() {
	render::groupbox::begin("On widgets", "", render::groupbox::four);
	widgets::button("Every button in here");
	{
		style::scoped look(style::fills::button, shaders::stripes{ .width = 8.f }); // up to the end of the scope
		widgets::button("Only this one");
	}
	core::same_line();
	{
		style::scoped look(style::fills::button, shaders::neon{});
		widgets::button("Past its edges");
	}
	static bool on = true;
	static float value = 60.f;
	static int picked = 0;
	const char* const choices[] = { "One", "Two" };
	widgets::toggle("Toggle", &on);
	widgets::slider_float("Slider", &value, 0.f, 100.f, "%.0f");
	widgets::segmented("Choices", &picked, choices, count(choices));
	render::groupbox::end();
}

static void drawing_box() {
	render::groupbox::begin("Drawn by hand", "", render::groupbox::four);
	const float rounding = 8.f * style::scale;
	t_typeface* const font = style::themes::active.fonts.title.get();
	const t_vec2 pos = core::cursor();
	core::layout(render::text::size("On text", nullptr, font));
	render::text::draw(core::drawlist(), pos, shaders::shine{}, "On text", nullptr, font);
	const t_rect dots = tile(90.f), stripes = tile(50.f);
	effects::draw(core::drawlist(), dots.Min, dots.Max, shaders::dots{}, { rounding });
	effects::draw(core::drawlist(), stripes.Min, stripes.Max, shaders::stripes{ .color_a = t_color(255, 176, 64), .color_b = t_color(40, 40, 40), .width = 16.f }, { rounding });
	render::groupbox::end();
}

static void image_box() {
	render::groupbox::begin("With a picture", "", render::groupbox::four);
	const resources::images::t_image& picture = resources::images::get("test");
	const t_vec2 room = core::available();
	const float fit = picture.size.x > 0.f ? ImMin(room.x / picture.size.x, room.y / picture.size.y) : 0.f;
	const t_vec2 min = core::cursor();
	core::layout(picture.size * fit);
	effects::draw(core::drawlist(), min, min + picture.size * fit, shaders::ripple{ .image = picture.texture }, { 8.f * style::scale });
	render::groupbox::end();
}

static void glass_box() {
	render::groupbox::begin("Over other things", "", render::groupbox::four);
	const t_rect area = tile(150.f);
	t_drawlist* drawlist = core::drawlist();
	const float line = render::text::size("a").y;
	int n = 0;
	for (float y = area.Min.y; y + line < area.Max.y; y += line)
		render::text::draw(drawlist, t_vec2(area.Min.x, y), style::themes::active.text, n++ % 2 ? "it's bent at the edges of the glass, or by the picture in it" : "a shader can change whatever has been drawn under its shape");
	const t_vec2 half(70.f * style::scale, 45.f * style::scale), left(ImLerp(area.Min.x, area.Max.x, 0.25f), area.GetCenter().y), right(ImLerp(area.Min.x, area.Max.x, 0.75f), left.y);
	effects::draw(drawlist, left - half, left + half, shaders::lens{ .reach = 0.f }, { 24.f * style::scale }); // it only looks inwards
	effects::draw(drawlist, right - half, right + half, shaders::relief{ .image = resources::images::get("test").texture, .reach = 14.f }, { 24.f * style::scale });
	render::groupbox::end();
}

void gallery::images() {
	resources::images::add("test", demo::image_data::test, demo::image_data::test_size);
}

void gallery::window() {
	style::fills::window = shaders::aurora{}; // the theme's colors, also after it changes. these could be set once, before the first frame
	style::fills::button = shaders::spotlight{};
	style::fills::accent = shaders::stripes{ .width = 6.f };

	window::begin("gallery", t_vec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	widgets_box();
	drawing_box();
	image_box();
	glass_box();
	window::end();

	style::fills::window = style::fills::button = style::fills::accent = {};
}
