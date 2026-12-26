#pragma once
#include <functional>
#include <string>
#include <string_view>

// what an app wants to know again the next time it starts, as lines of "name = value" in a file for each kind. a file is read once. what changes
// is written about a second later, by another thread, and what's in the file besides that stays: lines that another version of the app knows, and
// what was written by hand
namespace celosia::saved {
	enum e_file { settings, windows };
	const std::string* find(e_file file, std::string_view name); // null when there's none by that name. good until the next set()
	void set(e_file file, std::string_view name, const std::string* value); // null takes the line away
	void each(e_file file, const std::function<void(const std::string& name, const std::string& value)>& f);
	void write_now(); // what changed, and waits for it
	std::string path(e_file file);
	std::string changed(std::string text, std::string_view name, const std::string* value); // the text of such a file with that in it

	// for tests, nothing is read or written then
	void in_memory(bool now);
	const std::string& memory(e_file file); // what would be in the file
	void start_with(e_file file, std::string text);
}
