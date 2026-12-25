#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "../types.h"

// files from other programs, dropped on the window or in the clipboard. widgets::takes_files() is what an app has of it. that's the
// only one to ask the platform for any, so an app without it doesn't have the rest either
namespace celosia::given {
	struct t_offer { // what the other program says that there is
		std::vector<std::string> paths; // utf-8
		std::vector<std::string> names; // of files that aren't there yet, when there are no paths. for a picture that has none it's "picture.png"
		bool text = false;
	};
	struct t_contents { // of those, it can take a while to get them
		std::vector<std::vector<unsigned char>> files; // in the same order, empty when there was nothing after all
		std::atomic<bool> there = false;               // that's all of it, ui::wake() comes after it
	};

	std::string only_name(std::string_view name); // the other program made it up. a file is saved under it, it can't lead anywhere else

	// for the platform, about the window it's in
	bool drag(t_vec2 pos, const t_offer& offer); // over the window. true when what's there takes it
	void drag_ends();                            // it's elsewhere now
	bool drop(const std::shared_ptr<t_contents>& contents = nullptr); // where it was last. null when there are paths. true when something took it

	// from the platform
	void take_drops();      // other programs' things can be dropped on the window that's drawn, from now on
	t_offer in_clipboard(); // waits for the program that has it, but not for long
	std::shared_ptr<t_contents> copied(const t_offer& offer); // what's in the files of that one, another thread reads it

	// the clipboard of tests
	inline t_offer offscreen;
	inline std::vector<unsigned char> offscreen_file;
	std::shared_ptr<t_contents> just(std::vector<unsigned char> file); // that one, it's there already
}
