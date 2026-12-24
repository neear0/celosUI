#include "signup.h"
#include <ui/ui.h>

#ifdef _WIN32
#include <Windows.h>
#endif

int main() {
#ifdef _WIN32
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // see examples/demo/main.cpp
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
    celosia::initialize::context();
    celosia::ui::size = celosia::t_vec2(420.f, 360.f);
    if (!celosia::platform::create("Sign up", celosia::t_vec2(0, 0), celosia::ui::size))
        return 1;
    celosia::initialize::fonts();
    while (celosia::platform::poll())
        celosia::ui::render(signup);
    celosia::platform::destroy();
    celosia::initialize::destroy();
    return 0;
}
