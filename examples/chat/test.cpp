#include "chat.h"
#include <ui/testing/testing.h>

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
	return testing::finish();
}
