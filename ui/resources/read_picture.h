#pragma once
#include <atomic>
#include <string>
#include <vector>

// a file with a picture in it made into pixels, for resources::pictures. any thread can

namespace celosia::reading {
	struct t_head {
		int width = 0, height = 0; // of the picture the right way up, 0 when it can't be shown
		int turned = 1;            // how it's in the file: a camera that's held sideways only notes that. exif's orientation, 1 to 8
	};
	t_head head(const unsigned char* file, size_t size);
	t_head head(const std::string& path); // only reads the file's beginning

	struct t_pixels {
		t_head head;
		std::vector<unsigned char> rgba; // empty when it can't be read
		bool opaque = true;
	};
	std::vector<unsigned char> bytes(const std::string& path); // of a file, empty when it isn't one
	// width x height of them, the right way up and not larger than it is. what's the head of another picture than expected doesn't get any
	t_pixels pixels(const unsigned char* file, size_t size, const t_head& expected, int width, int height);
	inline std::atomic<int> count = 0; // how often that was done, for tests
}
