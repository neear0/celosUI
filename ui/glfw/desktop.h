#pragma once
#include "dbus.h"
#include "ui_glfw.h"

// what the user set up in the desktop on linux, see desktop.cpp

namespace celosia_glfw::desktop {
	void ask();                                              // from here on it's known, a moment later
	const celosia::platform::t_preferences& preferences();   // less movement, more contrast and the like
	bool readers_moved(std::string* address);                // true when screen readers were turned on or off since the last time, and where they are now. empty: off
	void close();

	// what else is asked of the desktop's programs goes over the same connection
	dbus::t_connection* connection(); // null when there's nobody on the other side
	void hear(void (*take)(dbus::t_message& message)); // everything that comes in from now on, on the connection's thread
}
