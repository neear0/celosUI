#pragma once
#include "../ui.h"

// keys that work while another program is in front, on linux. see platform::hotkey()

namespace celosia_glfw::hotkeys {
	bool in_wayland(); // x11 only hears of the keys that are pressed in one of its own windows there
	// asks the desktop for them, and for no others anymore. false when it has none to give away, then x11's have to do. that may turn out later
	bool by_portal(const std::vector<celosia::platform::t_asked_keys>& all);
	void again(); // take_keys() once more
}
