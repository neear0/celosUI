#pragma once
#include <string>
#include <vector>

// the app the way the system knows it: what it's called and its icon
namespace celosia::platform {
	// "Celos", and which app that is: "com.example.celos", on linux its .desktop file is called that. set them before create(). without a
	// name it's the title of the window, and that's also what tells it from other apps then
	inline std::string app_name, app_id;

	struct t_icon { // a picture of any size, the system gets it as large as it wants it. 256 x 256 is enough for all of them
		std::vector<unsigned char> rgba; // 4 bytes per pixel, row after row
		int width = 0, height = 0;
		t_icon() = default;
		t_icon(const unsigned char* png, int png_size); // one that's compiled in, see resources::images. empty when it isn't a png
		t_icon(std::vector<unsigned char> rgba, int width, int height) : rgba(std::move(rgba)), width(width), height(height) {}
		t_icon sized(int size) const; // square and that large, or as large as it is when that's less
	};
	void set_icon(const t_icon& icon); // the app's, all its windows have it from now on. on windows it's the one in the .exe without it
	inline t_icon icon;

	// for the platform
	inline std::string opened_as; // the title that create() got
	std::string name_of_app();
	std::string id_of_app();      // letters, digits, dots and lines, "celosia-ui" when the app has none
}
