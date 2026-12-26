#include "viewer.h"
#include <ui/testing/testing.h>
#include <ui/system/paths.h>

#include <filesystem>

using namespace celosia;
using testing::check;

int main() {
	if (!testing::start())
		return 1;
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / "celosui_some_pictures";
	std::filesystem::create_directories(folder);
	for (int i = 1; i <= 3; i++)
		resources::images::save(utf8_of(folder / ("picture " + std::to_string(i) + ".png")), std::vector<unsigned char>(40 * i * 30 * 4, (unsigned char)(i * 80)), 40 * i, 30);

	testing::t_app app(viewer);
	const auto large = [&](const char* name) { // what it says about the one that's shown large
		const auto group = app.find(testing::t_what(name, accessibility::e_role::group));
		return group ? group->help : std::string();
	};
	check(app.has("Pictures") && !app.has("picture 1.png"), "there are none before a folder was picked");
	app.click("Open a folder...");
	app.pick("folder", { utf8_of(folder) });
	app.settle();
	check(app.has("picture 1.png") && app.has("picture 3.png"), "its pictures show");
	app.click("picture 2.png");
	app.settle();
	check(large("picture 2.png") == "80 x 30, 2 of 3" && !app.has("Open a folder..."), "a click shows one large");
	app.press(keys::right);
	const bool next = large("picture 3.png") == "120 x 30, 3 of 3";
	app.press(keys::right);
	check(next && large("picture 1.png") == "40 x 30, 1 of 3", "the arrows go on to the next one, and from the last to the first");
	app.press(keys::escape);
	check(app.has("Open a folder...") && app.has("picture 2.png"), "escape goes back to all of them");
	app.drop("Open a folder...", { { utf8_of(folder / "picture 3.png") } });
	app.settle();
	check(large("picture 3.png") == "120 x 30, 3 of 3", "one that's dropped shows with the others in its folder");
	app.start_again({ utf8_of(folder / "picture 2.png") });
	app.settle();
	check(large("picture 2.png") == "80 x 30, 2 of 3", "and one that the user opens with it while it runs");
	std::filesystem::remove_all(folder);
	return testing::finish();
}
