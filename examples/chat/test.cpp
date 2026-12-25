#include "chat.h"
#include <ui/testing/testing.h>
#include <ui/system/paths.h>

#include <filesystem>
#include <fstream>

using namespace celosia;
using testing::check;

int main() {
	if (!testing::start())
		return 1;
	testing::t_app app(chat);
	app.type("The preview stutters\n"); // the keyboard is in the message box from the start
	check(app.has("The preview stutters") && app.has("Stop"), "a message is sent with enter, and an answer to it begins");
	app.wait(6.0);
	check(app.has("Searched") && app.has("Read") && app.has("Allow"), "it looks for what's wrong and asks before it changes a file");
	app.wait(60.0);
	check(app.has("Allow") && !app.has("Changed"), "nothing happens until there's an answer");
	app.click("Searched");
	check(app.on("Searched") && app.has("Copy code"), "what it found is in the row");
	app.click("Allow");
	app.wait(8.0);
	check(!app.has("Allow") && app.has("Changed") && app.has("Ran the tests") && app.has("Send"), "allowed, it goes on to the end");

	app.type("/cl"); // the message box has the keyboard again
	check(app.has("/clear"), "a list of commands comes up while one is typed");
	app.press(keys::enter);
	check(app.has("What should I look at?") && !app.has("Searched"), "and the picked one is done");
	app.click("The preview stutters");
	app.wait(6.0);
	check(!app.on("Searched"), "what was open in a message before isn't in a new one");
	app.click("Deny");
	app.wait(4.0);
	check(app.has("Not changed") && !app.has("Ran the tests"), "denied, the file stays as it is");

	app.type("/again\n");
	app.frames(60);
	app.click("Stop");
	app.wait(4.0);
	check(app.has("Send") && !app.has("Allow"), "it stops when it's told to");

	const std::filesystem::path folder = std::filesystem::temp_directory_path() / "celosui_chat_files";
	std::filesystem::create_directories(folder);
	const std::string cat = utf8_of(folder / "cat.png"), notes = utf8_of(folder / "notes.txt"), song = utf8_of(folder / "song.mp3");
	resources::images::save(cat, std::vector<unsigned char>(60 * 40 * 4, 200), 60, 40);
	std::ofstream(notes) << "a cat";
	std::ofstream(song) << "la";
	app.drop("Send", { { cat, notes } });
	app.click("Add files");
	app.pick("files", { song });
	app.settle();
	check(app.has("Remove cat.png") && app.has("Remove notes.txt") && app.has("Remove song.mp3") && !app.disabled("Send"), "files that are dropped or picked go with the next message");
	app.click("Remove song.mp3");
	app.type("What is it?\n");
	app.wait(4.0);
	check(app.has("cat.png") && !app.has("Remove cat.png") && !app.has("song.mp3") && app.everything().find("60 x 40 pixels") != std::string::npos, "they're in it once it's sent, and there's an answer to them");
	app.click("notes.txt");
	const bool shown = platform::shown_path == notes;
	app.click("cat.png");
	app.settle();
	const bool large = app.has({ "cat.png", accessibility::e_role::dialog });
	app.press(keys::escape);
	app.settle();
	check(shown && large && !app.has({ "cat.png", accessibility::e_role::dialog }), "a click shows a picture large, and where other files are");
	std::filesystem::remove_all(folder);
	return testing::finish();
}
