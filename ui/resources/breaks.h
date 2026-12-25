#pragma once
#include <string_view>
#include <vector>

// where a line can break, the same for all text that wraps. it goes by unicode's rules (uax #14) as far as a ui needs them: after
// spaces, hyphens and slashes, between chinese and japanese characters but not before a full stop, and not inside of 3.14 or $20.
// thai, lao, khmer and burmese have no spaces between words. there a list says what the words are, celosui_scripts compiles it in

namespace celosia::resources::breaks {
	int last(std::string_view text, int line, int at); // the last place up to at where the line that begins at line can break, the next one starts there. line when it can't
	void find(std::string_view paragraph, std::vector<unsigned char>& starts); // all of them: 1 for every byte a line can start at

	// words.cpp:
	bool has_words(unsigned int c); // its script is written without spaces, and there's a list of its words
	void find_words(std::string_view text, std::vector<unsigned char>& starts); // 1 where one starts that has another before it, all others stay as they are
	void add_words(const unsigned char* list, int size); // made by assets/scripts/words.py
}
