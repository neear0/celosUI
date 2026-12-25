#pragma once
#include <filesystem>
#include <string>
#include <string_view>

// paths are utf-8 like all text, on windows std::filesystem would take them for something else
namespace celosia {
	inline std::filesystem::path path_of(std::string_view utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }
	inline std::string utf8_of(const std::filesystem::path& path) {
		const std::u8string text = path.u8string();
		return std::string(text.begin(), text.end());
	}
	inline std::string tidy(const std::filesystem::path& path) { // "/a/" and "/a/b/.." are /a
		const std::filesystem::path out = path.lexically_normal().make_preferred();
		return utf8_of(out.has_filename() || out == out.root_path() ? out : out.parent_path());
	}
}
