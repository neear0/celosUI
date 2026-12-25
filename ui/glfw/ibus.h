#pragma once
#ifndef _WIN32
#include "../glfw/ui_glfw.h"
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>

// ibus and fcitx, the input methods that linux desktops come with, spoken to over d-bus. fcitx understands what programs say to
// ibus, so that's all there is. they're asked about every key while text is typed, and glfw gets the ones they have no use for
// once the answer is there

namespace celosia_glfw::ibus {
	bool runs();                                       // one does, and it can be reached
	bool ask(GLFWwindow* window, const XEvent& event); // about a key that went down or up. false when it's glfw's right away
	bool waits();                                      // for an answer
	bool leads(XKeyEvent key);                         // it may lead the keyboard elsewhere, see input::settled()
	bool may_lead();                                   // one that they're asked about, when they have no use for it
	inline bool gives = false;                         // glfw gets a key, nobody is asked about it any more
	void listen(int milliseconds);                     // takes what they said, and gives them that long to answer for the keys
	void set_text_input(const t_rect* cursor);         // see platform::set_text_input()
	void end_composition();
	void forget(GLFWwindow* window);                   // the keys of its that they're still asked about
	void close_window(GLFWwindow* window);
	void close();
}
#endif
