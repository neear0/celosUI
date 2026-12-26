#include "ui.h"
#ifdef _WIN32
#include <windows.h>
#include "win32/utf16.h"
#else
#include "glfw/dbus.h"
#include <chrono>
#endif

// in a file of its own, an app that doesn't use it and has other fonts doesn't have the default ones in its executable

// there's no window. why is on the console, but most people don't start an app from there
#ifdef _WIN32
static void say_so(const char* title) { MessageBoxW(nullptr, celosia_win32::wide(celosia::platform::no_window).c_str(), celosia_win32::wide(title).c_str(), MB_ICONERROR); }
#else
static void say_so(const char* title) { // like any other notification, see glfw/notices_dbus.cpp
    using namespace celosia_glfw::dbus;
    t_writer values;
    values.text(celosia::platform::name_of_app());
    values.number(0u);
    values.text(celosia::platform::app_id); // its icon has that name, when it's installed
    values.text(title);
    values.text(celosia::platform::no_window);
    values.end_array(values.begin_array(4)); // no buttons
    const t_writer::t_array hints = values.begin_array(8);
    values.align(8);
    values.text("urgency");
    values.signature("y");
    values.number((uint8_t)2);
    values.end_array(hints);
    values.number(0); // it stays until it's clicked
    std::atomic<bool> over = false;
    t_connection desktop;
    if (!desktop.open(session_address(), [&over](const t_message& message) { over = over || message.type != t_message::signal; })) // shown, not shown, or nobody's there
        return;
    const char* const shows_them = "org.freedesktop.Notifications";
    desktop.send(call_to(shows_them, "/org/freedesktop/Notifications", shows_them, "Notify", "susssasa{sv}i", values));
    for (int i = 0; i < 500 && !over; i++) // who shows them may have to be started for it
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
}
#endif

int celosia::ui::run(const char* title, void (*window)()) {
#ifdef _WIN32
    SetDefaultDllDirectories(platform::own_dlls ? LOAD_LIBRARY_SEARCH_DEFAULT_DIRS : LOAD_LIBRARY_SEARCH_SYSTEM32); // never from the folder it was started in
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // platform::create() scales the ui, windows would stretch the picture of it
#endif
    if (!resources::fonts::has("default"))
        initialize::fonts();
    if (!platform::create(title, platform::in_the_middle, size)) {
        say_so(title);
        return 1;
    }
    while (platform::poll())
        render(window);
    platform::destroy();
    initialize::destroy();
    return 0;
}
