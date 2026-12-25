#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// files an app gets from the user and gives back. their names are utf-8, like all text
namespace celosia::dialog {
	struct t_file_kind {
		std::string name;    // "Pictures"
		std::string endings; // "png jpg jpeg", everything when it's empty
	};
	struct t_file_options {
		std::string title;              // of the window to pick in, the system has one when it's empty
		std::vector<t_file_kind> kinds; // what can be picked, the first one to begin with. everything when there are none
		bool several = false;           // more than one of them, for open_file()
		std::string folder;             // where it starts, when it's empty where it was the last time
		std::string name;               // for save_file(): what the file is called, unless the user changes it
		std::string button;             // what's on the one that picks, the system has a word for it when it's empty
	};

	// the system's own window to pick files in. the app goes on meanwhile, and what was picked is there once it was. by a name of
	// yours, from anywhere, also from inside a menu:
	//   if (widgets::button("Open...")) dialog::open_file("picture", { .kinds = { { "Pictures", "png jpg jpeg" } } });
	//   for (const std::string& path : dialog::picked("picture")) show(path);
	void open_file(std::string_view name, const t_file_options& options = {});
	void open_folder(std::string_view name, const t_file_options& options = {});
	void save_file(std::string_view name, const t_file_options& options = {}); // where to write something to. when there's a file already the user was asked, and an ending that was left out is there
	std::vector<std::string> picked(std::string_view name); // once. nothing when it was closed without picking any
	bool picking(std::string_view name); // it's open

	// for the platform and tests
	struct t_pick { // one of those windows
		enum e_what { files, folder, save } what = files;
		std::string name; // what the app calls it
		t_file_options options;
		enum e_state { waits, answered, missing }; // missing: the system has no such window
		std::atomic<int> state = waits;
		std::vector<std::string> paths; // once it's answered
	};
	std::shared_ptr<t_pick> pick_of(std::string_view name); // null when it isn't open
	void answer(t_pick& pick, std::vector<std::string> paths, int kind = 0); // from any thread. kind: which one of the kinds it was on, for the ending
	void miss(t_pick& pick);
	void each_ending(std::string_view endings, const std::function<void(std::string_view ending)>& f);
}

namespace celosia::platform {
	std::string address_of(std::string_view path); // file:///home/ada/a%20picture.png
	std::string file_at(std::string_view address); // the path, empty when it isn't a file's
}
