#pragma once
#include <string_view>
#include <vector>

// what changed between two texts, line by line, and in lines that only changed a little the words that did. widgets::diff() shows it
namespace celosia::code {
	// these lines of the first text became these of the second one. what was only put in has none of the first one, what was only
	// taken out none of the second one
	struct t_change {
		int before, before_end, after, after_end;
		bool operator==(const t_change&) const = default;
	};

	struct t_compared {
		std::vector<int> before, after; // where each line begins, and after the last one how long the text is
		std::vector<t_change> changes;  // in order. all that's between them is the same
		int until = 0;                  // how many lines of the first text it goes up to, all of them unless more of the second one is coming

		std::string_view line(std::string_view text, bool of_after, int i) const; // without what ends it
		int lines(bool of_after) const { return (int)(of_after ? after : before).size() - 1; }
		int changed(bool of_after) const; // how many lines were taken out of the first text, or put into the second one
	};
	// growing: more of the second text is coming, so what isn't in it yet isn't gone
	void compare(std::string_view before, std::string_view after, t_compared* to, bool growing = false);

	struct t_span { int begin, end; }; // in the text
	// adds the words that changed, in the lines of one of the changes that are still alike. there are none for a line that's new or gone
	void changed_words(std::string_view before, std::string_view after, const t_compared& compared, const t_change& change, std::vector<t_span>* removed, std::vector<t_span>* added);
}
