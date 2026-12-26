#pragma once
#include "../layout/layout.h"
#include "table.h"
#include <string>
#include <vector>

// the columns of a table the way the user has them: which one comes first, how wide they are and which are hidden, and what the rows are
// sorted by. as text that's a name and what's different about it, one after the other: "Name" 220 "Size" down "Owner" hidden.
// only for table.cpp
namespace celosia::widgets {
	class t_shown_columns {
	public:
		struct t_one {
			int column;   // in the app's
			t_id name;
			float width = 0.f;             // that the user gave it, at scale 1. 0 is none
			bool hidden = false;
			float widest = 0.f;            // of what it showed so far and its name, with the room around it. for one that's as wide as that, see fits()
			bool measured = false;         // some of the rows were looked at for it
			float tallest = 0.f;           // of the widgets in it
			bool cut = false;              // some of those are wider than it is
			float left = 0.f, right = 0.f; // in this frame, from the beginning of the first one
		};
		std::vector<t_one> all; // in the order they show
		bool down = false;      // the largest first
		bool changed = false;   // by the user, so it has to be written down

		bool follow(const t_table_source& source); // true when the app has others than the last time
		bool fits(const t_table_source& source, const t_one& one) const; // it's as wide as what's in it
		void place(const t_table_source& source, float room);
		float width() const; // of all of them
		void forget_sizes(); // of what's in them, it's drawn in another size now
		const t_one* sorted() const; // null when the rows are the way the app has them
		void sort_by(t_id name, bool down);
		void move(int from, int to); // the ones between them make room
		void reset(const t_table_source& source); // the way the app has them
		std::string text(const t_table_source& source) const; // empty when nothing is different
		void read(const t_table_source& source, std::string_view text);

	private:
		void add_missing(const t_table_source& source); // those that aren't in all go behind the one that the app has them behind

		t_id sorted_name = 0;
		std::vector<layout::t_size> sizes;
		std::vector<float> widths;
	};
}
