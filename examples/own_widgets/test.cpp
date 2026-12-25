#include "own.h"
#include <ui/testing/testing.h>

using namespace celosia;
using testing::check;

int main(int argc, char** argv) {
	if (!testing::start({ 420.f, 360.f }))
		return 1;
	testing::t_app app(own_widgets);
	app.click("Lamp");
	check(app.on("Lamp"), "a click lights the lamp");
	app.click(app.find("Rating")->rect.min + t_vec2(55.f, 10.f)); // in the middle of the five, click("Rating") counts the label too
	check(app.value("Rating") == "3 of 5", "a star is clicked");
	app.press(keys::tab); // after a click the first one shows where the keyboard is
	app.press(keys::right);
	check(app.value("Rating") == "4 of 5", "the right arrow adds one");
	app.set("Rating", 1);
	check(app.value("Rating") == "1 of 5", "a screen reader can set it");
	app.set("Rating", 4);

	app.drag("Gain", { 0.f, -75.f });
	check(app.value("Gain") == "50", "pulled up by half of its way the knob is half on");
	app.click("Gain");
	check(app.value("Gain") == "50", "a click alone doesn't turn it");
	app.press(keys::tab);
	app.press(keys::tab);
	app.press(keys::up, { keys::shift });
	check(app.value("Bass") == "+2", "the keyboard turns the next one");
	app.drag("Bass", { 0.f, 1000.f });
	check(app.value("Bass") == "-12", "it stops at its end");
	app.set("Bass", 6);
	check(app.disabled("Off"), "one that's off can't be used");
	if (argc > 1)
		app.save(argv[1]);
	return testing::finish();
}
