#include "chat.h"
#include <ui/ui.h>

using namespace celosia;

int main() {
	variables::title = { "celos", "Chat" };
	platform::resizable = true;
	platform::topmost = false;
	style::titlebar::buttons = true;
	return ui::run("CelosUI chat", chat);
}
