#pragma once

// a window next to the app's that shows what it costs and how it looks, and changes that while the app runs. like what a
// browser has on f12, which is also the key for it in a debug build. an app can open it itself in any build:
//   if (widgets::button("Tools")) tools::open();
namespace celosia::tools {
	void open();  // about the window it's called from. one that's open already comes to the front, and is about this one then
	void point(); // the same, and what's clicked in that window next is looked at: what it is, where in the code it's made and what it's drawn with. nothing there gets that click, escape ends it. shift and the key do that too
	void close();
	bool is_open();
	inline constexpr const char* title = "Tools##celosui"; // of the window, for windows:: and tests
	inline int key = 0x7B; // f12, which is keys::f1 + 11, in a debug build. 0 is none

	void follow_key(); // for ui::begin()
}
