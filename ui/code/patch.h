#pragma once
#include "compare.h"
#include <string>

// what git diff, git show and diff -u print, taken apart into the files that changed. widgets::patch() shows it
namespace celosia::code {
	struct t_patched { // a file, with the lines of it that are in there
		std::string name, name_before; // name_before: only when it was called something else
		enum e_what : unsigned char { changed, created, deleted, binary } what = changed; // binary: there's nothing to show of it
		std::string_view all;          // the part of the patch that's about it
		std::string before, after;     // its lines before and after that, one part right after the other
		t_compared compared;           // the two
		struct t_from { int before, after, number_before, number_after; }; // a part begins with these lines, and these are their numbers in the file. 0 when it doesn't say
		std::vector<t_from> parts;
	};
	// how many files there are. what isn't about one, like the message of a commit, is left out. the ones in to are used again
	int read_patch(std::string_view patch, std::vector<t_patched>* to);
}
