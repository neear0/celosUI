#include "gallery.h"

#ifdef _WIN32
#include <Windows.h>
#endif

int main() {
#ifdef _WIN32
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // see examples/demo/main.cpp
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
	celosia::initialize::context();
	celosia::variables::title = { "shader", "s" };
	celosia::platform::resizable = true;
	celosia::platform::min_size = celosia::t_vec2(600.f, 420.f);
	if (!celosia::platform::create("CelosUI shaders", celosia::t_vec2(0, 0), celosia::ui::size))
		return 1;
	celosia::initialize::fonts();
	gallery::images();

	while (celosia::platform::poll())
		celosia::ui::render(gallery::window);

	celosia::platform::destroy();
	celosia::initialize::destroy();
	return 0;
}
