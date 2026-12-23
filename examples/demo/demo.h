#pragma once
#include "../../ui/ui.h"

// the demo: a window with a tab showing every widget and one for changing the look
namespace demo {
	void images();  // loads the pictures it shows, after platform::create()
	void window();  // the whole window, what ui::render() is given
	void sidebar(); // the tabs on the left

	namespace image_data { // compiled into the binary, see ui/resources/embed_resources.cmake
		extern const unsigned char* const test;
		extern const int test_size;
	}
}
