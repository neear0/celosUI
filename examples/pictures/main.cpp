#include "viewer.h"
#include <ui/ui.h>
#include <ui/system/paths.h>

#ifdef _WIN32
#include <windows.h>
#endif

// celos_pictures ~/Pictures

using namespace celosia;

int main(int argc, char** argv) {
#ifdef _WIN32
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // see examples/demo/main.cpp
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
	if (argc > 1)
		open(utf8_of(argv[1]));
	initialize::context();
	variables::title = { "celos", "Pictures" };
	platform::resizable = true;
	platform::topmost = false;
	style::titlebar::buttons = true;
	if (!platform::create("CelosUI pictures", t_vec2(0.f, 0.f), ui::size))
		return 1;
	initialize::fonts();

	while (platform::poll())
		ui::render(viewer);

	platform::destroy();
	initialize::destroy();
	return 0;
}
