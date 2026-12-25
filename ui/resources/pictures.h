#pragma once
#include "../types.h"
#include <string>
#include <string_view>
#include <vector>

namespace celosia::widgets { struct t_file; }

// pictures that aren't compiled in: photos, what the user picked or dropped. widgets::picture() shows them, this is for drawing them
// yourself. they're read, turned the right way up and made as small as they're shown on other threads, so a folder full of photos
// neither stops the app nor fills its memory
namespace celosia::resources::pictures {
	inline constexpr const char* endings = "png jpg jpeg gif bmp"; // what can be read, for widgets::takes_files() and dialog::open_file(). of a gif it's the first picture
	struct t_from { // the path of a file in utf-8, or what's in it
		t_from(std::string_view path) : path(path) {}
		t_from(const std::string& path) : path(path) {}
		t_from(const char* path) : path(path) {}
		t_from(const std::vector<unsigned char>& contents) : contents(contents.data()), size(contents.size()) {}
		t_from(const widgets::t_file& file);
		std::string_view path;
		const unsigned char* contents = nullptr;
		size_t size = 0;
	};
	struct t_picture {
		t_texture texture = nullptr; // null until it's read, look again in the next frame. there comes one when it is
		t_vec2 size;                 // the picture's own in pixels, 0 until it's known
		bool opaque = true;          // nothing shows through it
		bool failed = false;         // there's no such file, or it can't be shown
	};
	// call it in every frame that shows it. shown is how large all of it is drawn, in pixels of the screen: it's made for just that size.
	// while the size changes there's one that's about right. without it only the size is found out, which is there in the same frame mostly
	t_picture get(const t_from& from, t_vec2 shown = {});
	t_vec2 fitting(t_vec2 size, t_vec2 room, bool fill = false); // how large a picture of that size is in there, in whole pixels. fill: none of the room is empty, it may be longer than that
	void changed(std::string_view path); // there's another picture in the file now. what it was shows until that's read
	inline size_t budget = size_t(256) << 20; // bytes of textures. when it's more, those go that weren't shown for the longest time, until they're shown again
	inline bool wait_offscreen = true;        // for them, so a test sees them in the first frame
	inline void (*free_all)() = nullptr;      // set when there are any, platform::destroy() calls it

	struct t_in { // a folder with the pictures of a text, for widgets::markdown()
		std::string_view folder;
		t_picture (*get)(const t_from& from, t_vec2 shown) = nullptr;
	};
	inline t_in in(std::string_view folder) { return { folder, get }; }
}
