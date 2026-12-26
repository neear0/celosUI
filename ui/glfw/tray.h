#pragma once
#include "ui_glfw.h"

// the icon next to the clock on linux. today's panels ask the app about it over d-bus, see tray_dbus.cpp. older and small ones only have room
// for a window of the app's, see tray_x11.cpp, and everything about it is the app's to draw then, see tray_menu_x11.cpp

namespace celosia_glfw::tray {
	using t_look = std::shared_ptr<const celosia::platform::t_tray_look>;

	// from any thread
	void dock(const t_look& look);           // it goes into an older panel, once there is one. null takes it out of there
	void docked(bool now);                   // whether it's in one, for whoever knows about both kinds
	void clicked_with(std::string token);    // the app may come to the front for that click, see x11::user_asked()

	// from the ui's
	void undock();                           // for good, dock() starts over
	void open_menu(const t_rect& icon);      // where that is on the screen
	void open_tip(const t_rect& icon);
	void close_tip();
}
