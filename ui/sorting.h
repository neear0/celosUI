#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// putting a lot of rows in order and finding some of them, for tables and lists of files. texts go the way people sort them and look
// for them: Muller, MÜLLER and müller are the same, and "file 2" comes before "file 10". all of it can be done by another thread
namespace celosia {
	void add_plain(std::string& to, std::string_view text);    // in small letters and without marks. never longer than the text
	void add_sort_key(std::string& to, std::string_view text); // of two texts the one whose key has the smaller bytes comes first. nothing for an empty one

	inline constexpr uint64_t no_sort_key = UINT64_MAX; // of a number that isn't there, it goes to the end
	uint64_t sort_key(double number);
	uint64_t sort_key(int64_t number);

	struct t_many_texts { // in one piece
		std::string all;
		std::vector<size_t> ends;
		void end_one() { ends.push_back(all.size()); } // it's what was added to all since the last one
		int count() const { return (int)ends.size(); }
		size_t begin_of(int i) const { return i > 0 ? ends[i - 1] : 0; }
		std::string_view operator[](int i) const { return std::string_view(all.data() + begin_of(i), ends[i] - begin_of(i)); }
	};

	struct t_in_order {
		std::vector<int> rows;
		std::vector<char> like_last; // by position: it has the same key as the one before it
		int without = 0;             // so many at the end have none
		void turn_around();          // the largest first. those with the same key stay the way they are, and those without one at the end
	};
	// rows with the smallest key first, those with the same one stay in the order they came in. the keys are by row
	t_in_order in_order(const std::vector<int>& rows, const std::vector<uint64_t>& keys);
	t_in_order in_order(const std::vector<int>& rows, const t_many_texts& keys);

	std::vector<std::string> plain_words(std::string_view text);                               // what somebody typed to look for
	bool has_words(std::string_view plain, const std::vector<std::string>& words);             // all of them, anywhere in it
	std::vector<char> which_have(const t_many_texts& plain, const std::vector<std::string>& words); // for each
}
