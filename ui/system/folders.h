#pragma once
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>
#include "../sorting.h"

// what's in folders and where the user has theirs, for the window to pick files in. a slow disk or one that's far away can take
// a while, so it's another thread that asks for it
namespace celosia {
	struct t_file_entry {
		std::string name;
		bool folder = false, hidden = false;
		uint64_t size = 0;
		std::time_t changed = 0;
	};
	struct t_folder {
		std::vector<t_file_entry> entries; // folders first, by name
		t_many_texts plain; // the names, for finding some of them
		bool readable = false;
	};
	struct t_place {
		std::string name, path;
		bool apart = false; // from the ones before it
	};

	t_folder read_folder(const std::string& path);
	std::string home_folder();
	bool make_folder(const std::string& path); // for the app's own files, nobody else can look into it. true when it's there
	std::vector<t_place> find_places(const char* home_name, const char* computer_name); // the user's folders, what's pinned in the file manager, and drives
}
