#include "viewer.h"
#include <ui/ui.h>

// celos_pictures ~/Pictures

using namespace celosia;

int main() {
	platform::app_id = "celosui.pictures";
	if (platform::runs_already()) // that one shows the picture
		return 0;
	variables::title = { "celos", "Pictures" };
	platform::resizable = true;
	platform::topmost = false;
	style::titlebar::buttons = true;
	windows::keep_places(); // it's where it was the last time
	return ui::run("CelosUI pictures", viewer);
}
