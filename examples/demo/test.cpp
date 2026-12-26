#include "garden.h"
#include "shader_text.h"
#include <ui/testing/testing.h>

#include <filesystem>
#include <fstream>
#include <iterator>

using namespace celosia;
using testing::check;

static std::string without_returns(std::string text) { // git may write files with \r\n on windows
	std::erase(text, '\r');
	return text;
}

int main() {
	if (!testing::start({ 1240.f, 780.f }))
		return 1;
	{ // the names and colors come from the number alone
		check(demo::name_of(demo::traits(1)) == "Velvet Ember" && demo::name_of(demo::traits(9725)) == "Thunder Habanero", "a seed always grows the same flower");
		bool fine = true;
		for (int seed = 1; seed <= demo::seed_count; seed += 997) {
			const demo::t_traits of = demo::traits(seed);
			fine &= of.hue >= 0.f && of.hue <= 1.f && of.height > 0.f && of.plumes > 0 && !demo::name_of(of).empty();
		}
		check(fine, "every seed grows something");
	}
	{ // what the page Shaders shows is what's really compiled
		const std::filesystem::path folder = std::filesystem::path(__FILE__).parent_path() / "shaders";
		const std::pair<const char*, std::string_view> all[] = {
			{ "cells", demo::shader_text::cells }, { "dusk", demo::shader_text::dusk }, { "fire", demo::shader_text::fire }, { "foil", demo::shader_text::foil },
			{ "hole", demo::shader_text::hole }, { "horizon", demo::shader_text::horizon }, { "rain", demo::shader_text::rain }, { "silk", demo::shader_text::silk },
		};
		for (const auto& [name, text] : all) {
			std::ifstream file(folder / (std::string(name) + ".hlsl"), std::ios::binary);
			const std::string code((std::istreambuf_iterator<char>(file)), {});
			check(code.empty() || without_returns(code) == without_returns(std::string(text)), "shader_text.cpp has the shaders as they are, if not run cmake -P ui/resources/embed_resources.cmake");
		}
	}

	testing::t_app app(demo::window);
	app.use([] {
		demo::looks();
		demo::images();
		accessibility::reduced_motion = accessibility::on;
	});
	app.frames(3);
	check(app.has("Velvet Ember"), "it opens with the first flower");
	app.click("Grow another");
	check(!app.has("Velvet Ember"), "another one grows");
	check(app.disabled("Set it on fire"), "nothing burns for who wants less motion");
	check(app.settle(), "and nothing moves then");

	const auto open = [&](const char* page) { return app.click({ page, accessibility::e_role::tab }) && app.on({ page, accessibility::e_role::tab }); }; // some of the names are on the pages too
	for (const char* const page : demo::pages)
		check(open(page), "each tab opens its page");

	open("Seeds");
	app.fill("Find a flower", "thunder habanero");
	app.settle();
	app.click("Thunder Habanero");
	app.click("Plant it");
	check(app.on({ "Bloom", accessibility::e_role::tab }) && app.has("Thunder Habanero"), "a flower that's found is planted");

	app.press("Ctrl+K");
	app.type("fireworks\n");
	check(app.on({ "Fireworks", accessibility::e_role::tab }), "ctrl+k opens a page");
	check(app.on("Peony, step 1") && !app.on("Peony, step 2"), "the rhythm it starts with");
	app.click("Peony, step 2");
	check(app.on("Peony, step 2"), "a step is switched on");
	app.click("Clear");
	check(!app.on("Peony, step 2") && !app.on("Peony, step 1"), "and all of them off");

	open("Shaders");
	app.click("Rain");
	check(app.has("drops"), "a shader's sliders come from its own code");
	app.set("drops", 80.0);
	check(app.everything().find("drops = 80") != std::string::npos, "and the code that draws it follows them");
	app.click("Buttons");
	app.use([] { check((bool)style::fills::button, "the buttons wear it"); });
	app.click("Buttons");
	app.use([] { check(!style::fills::button, "and take it off"); });

	open("Look");
	app.click("Candy");
	app.use([] { check(style::themes::chosen().name == style::themes::light.name && demo::garden.seed == 1906, "a card has a theme and a flower"); });
	app.click("From right to left");
	app.use([] { check(ui::right_to_left, "the window is mirrored"); });
	app.click("From right to left");

	app.use([] { accessibility::reduced_motion = accessibility::off; });
	open("Bloom");
	app.click("Set it on fire");
	app.wait(0.5);
	app.use([] { check(demo::garden.embers.size() > 50, "sparks fly from it"); });
	app.wait(6.0);
	app.use([] { check(demo::garden.grown == 1.f && !demo::garden.burning, "and it grows back"); });
	open("Fireworks");
	app.click("Write it");
	app.wait(2.0);
	open("Sparks");
	app.fill("What they form", "");
	app.fill("What they form", "yes");
	app.wait(1.0);
	check(app.value("What they form") == "yes", "sparks form what's typed, and nothing at all isn't a problem");
	return testing::finish();
}
