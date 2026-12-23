#include "gallery.h"
#include "../demo/demo.h" // the picture

#include <shaders/aurora.h>
#include <shaders/dots.h>
#include <shaders/lens.h>
#include <shaders/ripple.h>
#include <shaders/spotlight.h>
#include <shaders/stripes.h>

// what a shader can do in CelosUI: be the background of the window, fill the widgets, draw a picture, bend what's behind it.
// save one of the files in shaders/ while a debug build runs and the window shows the change

using namespace celosia;

static ImRect tile(float height) { // room for a shader as wide as the groupbox
	const ImVec2 min = core::cursor(), size(core::available().x - style::general::padding.x, height * style::scale);
	core::layout(size);
	return ImRect(min, min + size);
}

static void widgets_box() {
	render::groupbox::begin("On widgets", "", render::groupbox::four);
	widgets::button("Every button in here");
	{
		style::scoped look(style::fills::button, shaders::stripes{ .width = 8.f }); // up to the end of the scope
		widgets::button("Only this one");
	}
	static bool on = true;
	static float value = 60.f;
	static int picked = 0;
	const char* const choices[] = { "One", "Two" };
	widgets::toggle("Toggle", &on);
	widgets::slider_float("Slider", &value, 0.f, 100.f, "%.0f");
	widgets::segmented("Choices", &picked, choices, IM_ARRAYSIZE(choices));
	render::groupbox::end();
}

static void drawing_box() {
	render::groupbox::begin("Drawn by hand", "", render::groupbox::four);
	const float rounding = 8.f * style::scale;
	const ImRect dots = tile(90.f), stripes = tile(50.f);
	effects::draw(core::drawlist(), dots.Min, dots.Max, shaders::dots{}, { rounding });
	effects::draw(core::drawlist(), stripes.Min, stripes.Max, shaders::stripes{ .color_a = ImColor(255, 176, 64), .color_b = ImColor(40, 40, 40), .width = 16.f }, { rounding });
	render::groupbox::end();
}

static void image_box() {
	render::groupbox::begin("With a picture", "", render::groupbox::four);
	const resources::images::t_image& picture = resources::images::get("test");
	const ImVec2 room = core::available();
	const float fit = picture.size.x > 0.f ? ImMin(room.x / picture.size.x, room.y / picture.size.y) : 0.f;
	const ImVec2 min = core::cursor();
	core::layout(picture.size * fit);
	effects::draw(core::drawlist(), min, min + picture.size * fit, shaders::ripple{ .image = picture.texture }, { 8.f * style::scale });
	render::groupbox::end();
}

static void glass_box() {
	render::groupbox::begin("Over other things", "", render::groupbox::four);
	const ImRect area = tile(150.f);
	ImDrawList* drawlist = core::drawlist();
	const float line = render::text::size("a").y;
	int n = 0;
	for (float y = area.Min.y; y + line < area.Max.y; y += line)
		render::text::draw(drawlist, ImVec2(area.Min.x, y), style::themes::active.text, n++ % 2 ? "what's behind the glass" : "is bent at its edges and sharp in the middle");
	const ImVec2 center = area.GetCenter(), half(70.f * style::scale, 45.f * style::scale);
	effects::draw(drawlist, center - half, center + half, shaders::lens{ .reach = 0.f }, { 24.f * style::scale }); // it only looks inwards
	render::groupbox::end();
}

void gallery::images() {
	resources::images::add("test", demo::image_data::test, demo::image_data::test_size);
}

void gallery::window() {
	style::fills::window = shaders::aurora{}; // the theme's colors, also after it changes. these could be set once, before the first frame
	style::fills::button = shaders::spotlight{};
	style::fills::accent = shaders::stripes{ .width = 6.f };

	window::begin("gallery", ImVec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	render::groupbox::area(ImRect(ImVec2(0.f, style::titlebar::height), ui::size));
	widgets_box();
	drawing_box();
	image_box();
	glass_box();
	window::end();

	style::fills::window = style::fills::button = style::fills::accent = {};
}
