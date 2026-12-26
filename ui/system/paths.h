#pragma once
#include <filesystem>
#include <string>
#include <string_view>

// paths are utf-8 like all text, on windows std::filesystem would take them for something else
//   std::ifstream file(path_of(dialog::picked("text").front()));
namespace celosia {
	std::filesystem::path own_program(); // the file that runs, wherever it was started from
	bool read_file(std::string_view path, std::string* contents); // all of it. false when it can't be read
	inline std::filesystem::path path_of(std::string_view utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }
	inline std::string utf8_of(const std::filesystem::path& path) {
		const std::u8string text = path.u8string();
		return std::string(text.begin(), text.end());
	}
	inline std::string tidy(const std::filesystem::path& path) { // "/a/" and "/a/b/.." are /a
		const std::filesystem::path out = path.lexically_normal().make_preferred();
		return utf8_of(out.has_filename() || out == out.root_path() ? out : out.parent_path());
	}
	inline std::string decoded(std::string_view address) { // "a%20picture.png" is a picture.png
		std::string out;
		const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : -1; };
		for (size_t i = 0; i < address.size(); i++) {
			const int high = address[i] == '%' && i + 2 < address.size() ? digit(address[i + 1]) : -1, low = high >= 0 ? digit(address[i + 2]) : -1;
			out += low >= 0 ? (char)(high * 16 + low) : address[i];
			i += low >= 0 ? 2 : 0;
		}
		return out;
	}
	inline bool has_ending(std::string_view path, std::string_view endings) { // one of those: "png jpg jpeg". it's the same in large letters
		while (!endings.empty()) {
			const std::string_view ending = endings.substr(0, endings.find(' '));
			endings.remove_prefix(ending.size() < endings.size() ? ending.size() + 1 : endings.size());
			if (ending.empty() || path.size() <= ending.size() || path[path.size() - ending.size() - 1] != '.')
				continue;
			size_t same = 0;
			for (const std::string_view last = path.substr(path.size() - ending.size()); same < ending.size() && (last[same] | 0x20) == (ending[same] | 0x20); same++);
			if (same == ending.size())
				return true;
		}
		return false;
	}
}
