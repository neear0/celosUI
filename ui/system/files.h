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

	inline bool own_file_window = false; // celosui's own in place of the system's, it looks like the app. it's what comes when the system has none too
	inline struct t_words { // what that says, for apps in another language. drop is for widgets::takes_files()
		const char* open_file = "Open a file", * open_files = "Open files", * open_folder = "Open a folder", * save_file = "Save a file";
		const char* open = "Open", * save = "Save", * cancel = "Cancel", * new_folder = "New folder", * create = "Create", * back = "Back", * up = "The folder this one is in";
		const char* files = "Files", * places = "Places", * name = "Name", * size = "Size", * changed = "Changed", * kind = "Kind", * find = "Find", * home = "Home", * computer = "Computer";
		const char* empty = "There's nothing in this folder", * none = "Nothing in this folder fits", * unreadable = "This folder can't be opened", * missing = "There's no such place", * not_created = "The folder can't be made here";
		const char* time = "%Y-%m-%d %H:%M"; // of the last change, the way strftime() writes it
		const char* replace_title = "Replace the file?", * replace_text = "There's a file called \"%s\" already. What's in it is lost then.", * replace = "Replace";
		const char* drop = "Drop it here";
	} words;

	// for the platform and tests
	struct t_pick { // one of those windows
		enum e_what { files, folder, save } what = files;
		std::string name; // what the app calls it
		t_file_options options;
		enum e_state { waits, answered, missing }; // missing: the system has no such window
		std::atomic<int> state = waits;
		std::atomic<bool> shows = false; // the system says that its window is there. when it doesn't for a while, celosui's own comes
		std::vector<std::string> paths;  // once it's answered
	};
	std::shared_ptr<t_pick> pick_of(std::string_view name); // null when it isn't open
	void answer(t_pick& pick, std::vector<std::string> paths, int kind = 0); // from any thread. kind: which one of the kinds it was on, for the ending
	void miss(t_pick& pick);
	std::string title_of(const t_pick& pick);
	std::string with_ending(const std::string& path, const std::string& endings); // the first of them, when it has none
	void each_ending(std::string_view endings, const std::function<void(std::string_view ending)>& f);
}

namespace celosia::platform {
	std::string address_of(std::string_view path); // file:///home/ada/a%20picture.png
	std::string file_at(std::string_view address); // the path, empty when it isn't a file's
}
