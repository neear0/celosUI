#include "viewer.h"
#include <ui/ui.h>

#ifdef _WIN32
#include <windows.h>
#endif

// celos_pictures ~/Pictures

using namespace celosia;

int main() {
#ifdef _WIN32
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // see examples/demo/main.cpp
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
	platform::app_id = "celosui.pictures";
	if (platform::runs_already()) // that one shows the picture
		return 0;
	initialize::context();
	variables::title = { "celos", "Pictures" };
	platform::resizable = true;
	platform::topmost = false;
	style::titlebar::buttons = true;
	windows::keep_places(); // it's where it was the last time
	if (!platform::create("CelosUI pictures", t_vec2(0.f, 0.f), ui::size))
		return 1;
	initialize::fonts();

	while (platform::poll())
		ui::render(viewer);

	platform::destroy();
	initialize::destroy();
	return 0;
}
