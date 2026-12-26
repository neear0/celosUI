#include "chat.h"
#include <ui/ui.h>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace celosia;

int main() {
#ifdef _WIN32
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // see examples/demo/main.cpp
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
	initialize::context();
	variables::title = { "celos", "Chat" };
	platform::resizable = true;
	platform::topmost = false;
	style::titlebar::buttons = true;
	if (!platform::create("CelosUI chat", t_vec2(0.f, 0.f), ui::size))
		return 1;
	initialize::fonts();

	while (platform::poll())
		ui::render(chat);

	platform::destroy();
	initialize::destroy();
	return 0;
}
