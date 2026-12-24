#include "demo.h"

#ifdef _WIN32
#include <Windows.h>
#endif

int main() {
#ifdef _WIN32
    // dlls loaded at runtime only come from system32, never from next to the executable or the working directory
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    // windows doesn't stretch the window on scaled displays, platform::create() scales the ui to the monitor instead
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif

    celosia::initialize::context();
    demo::images(); // they're decoded while the window is made

    celosia::platform::resizable = true;
    celosia::platform::min_size = celosia::t_vec2(600.f, 420.f);
    if (!celosia::platform::create("Celosia UI", celosia::t_vec2(0, 0), celosia::ui::size))
        return 1;
    celosia::initialize::fonts(); // at the scale create() picked for the monitor

    while (celosia::platform::poll())
        celosia::ui::render(demo::window);

    // unload everything
    celosia::platform::destroy();
    celosia::initialize::destroy();
    return 0;
}
