#pragma once
#include "ui_glfw.h"

// what screen readers read apps with on linux (at-spi), see atspi.cpp

namespace celosia_glfw::atspi {
	void follow(int windows);            // whether the user turned them on. between two frames, the first time once a window shows
	void describe(GLFWwindow* window);   // the window's new accessibility::tree() is there
	void typed_at(GLFWwindow* window, const ImRect* cursor); // where text is typed in it, null when it isn't
	void announce(GLFWwindow* window, const char* text, bool now);
	void close_window(GLFWwindow* window);
	void close();
}
