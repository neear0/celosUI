#pragma once
#include "../resources/loading.h"
#include "../sorting.h"
#include "table.h"
#include <chrono>
#include <memory>
#include <optional>
#include <unordered_map>

// which of the app's rows a table shows and in which order. what they're sorted by and what's searched is read for a few milliseconds in
// each frame, another thread sorts and searches it, and up to then they stay the way they are. after that only rows that come or change
// are read and put where they belong, the others keep their order. only for table.cpp
namespace celosia::widgets {
	std::string_view text_of(t_table_value* value, const t_table_column& column); // what it shows, empty for a flag. good as long as the value

	class t_shown_rows {
	public:
		struct t_wanted {
			int by = -1; // the column, -1 for the order the app has them in
			bool down = false;
			std::string_view find;
			const std::vector<int>* find_in = nullptr; // the columns, from the first one the app has to the last
			const t_table_get* key = nullptr; // what tells rows apart, null when nothing does
			uint64_t version = 0;
			int first = 0, last = 0; // positions of those that are on the screen, they're looked at every time
			const std::vector<int>* also = nullptr; // and these rows, when some came or went
		};
		void follow(const t_table_source& source, const t_wanted& now); // the app's rows, some may have come, gone or changed since the last frame
		void update(const t_table_source& source, const t_wanted& now); // after that: puts them in order, and searches them
		void forget(); // the app has other columns
		void let_go(); // of all of it, the table isn't shown anymore
		int count() const { return searched ? (int)found.size() : rows; }
		int operator[](int position) const { return searched ? row_at(found[position]) : order ? row_at(order->rows[position]) : position; }
		int position_of(int row) const; // -1 when it doesn't show
		int known() const { return rows; } // so many the app had the last time
		int arrangement() const { return arranged; } // another number once they're somewhere else
		bool moved() const { return tells; } // some went somewhere else in this frame, went() says where
		enum { gone = -1, nobody_knows = -2 };
		int went(const t_table_source& source, const t_table_get* key, int row) const; // where one of the last frame is now

	private:
		struct t_keys { // what the rows are sorted by
			std::vector<uint64_t> numbers;
			t_many_texts texts;
		};
		struct t_found {
			std::shared_ptr<t_many_texts> texts;
			std::vector<char> has;
		};
		using t_order = std::shared_ptr<t_in_order>;

		int place_of(int row) const { return places_of.empty() ? row : places_of[row]; }
		int row_at(int place) const { return rows_at.empty() ? place : rows_at[place]; }
		void give_places();
		void take_place(int place, int why);
		void move(const t_table_source& source, const t_table_get* key, int count, const std::vector<int>& others);
		void renew(const std::vector<int>& changed);
		void start_over();
		bool is_known(const t_table_source& source, const t_table_get* key, int row) const;
		bool is_another(const t_table_source& source, int row) const;
		void sort(const t_table_source& source, const t_wanted& now);
		void put_in_order(const t_table_source& source, int from, bool some_left);
		void take(t_order sorted);
		void search(const t_table_source& source, const t_wanted& now);
		void show_found();
		void read_texts(const t_table_source& source, int row, std::string* to) const;

		std::chrono::steady_clock::time_point until; // there's time for reading in this frame
		int rows = 0;
		int arranged = 0;
		uint64_t version = 0;
		int looked_at = 0;             // up to there, for changes
		int to_look_at = 0;            // so many until all of them were, since the app said that something changed or had more or less of them
		bool hurry = false;            // it said so

		// all that's known about a row is under its place, which stays the same when the row's number changes because others come or go in front of it
		int places = 0;                // so many were given out
		std::vector<int> places_of, rows_at; // of each row, and at each place: below 0 once it's gone. empty while a row's number is its place
		std::vector<uint64_t> taken;   // a bit for each place whose row is gone
		std::vector<uint32_t> ids;     // what the key says there, as far as it was read
		std::vector<int> were_at, spare; // places_of from the last frame, when some moved, and one that isn't used
		std::unordered_map<int, int> renewed; // places that rows had before something in them changed, and have now
		bool tells = false, some_left = false;

		int by = -1;                   // what order is for
		bool down = false;
		t_order order;                 // of places, null while they are in the app's
		int in_order = 0;              // places up to there are in it
		bool lent = false;             // another thread reads it
		std::vector<uint32_t> says;    // of each when it was put there, 0 when it's at the end because all are sorted again
		bool old_order = false;        // they have to be
		std::unique_ptr<t_keys> keys;  // while they're read
		std::vector<uint32_t> keys_say;
		int keys_by = -1;
		std::optional<t_loading<t_order>> sorting; // by keys_by, the places up to sorting_to, and that way:
		int sorting_to = 0;
		bool sorting_down = false;

		std::string find;
		std::vector<std::string> words;
		std::vector<int> find_in;
		std::shared_ptr<t_many_texts> texts; // of all those columns of a row in one, null while they're searched
		bool old_texts = false, searched = false, find_again = false;
		std::optional<t_loading<t_found>> finding;
		std::vector<char> has;         // the words
		std::vector<int> found;        // places
		int found_for = 0;             // the arrangement
	};
}
