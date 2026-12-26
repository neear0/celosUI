#pragma once
#include <array>
#include <charconv>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

#include "../types.h"

// values the way they're written in a file: true, 0.5, "a text", 12 8 for a position, #FF8000 for a color. a list is one after the other
namespace celosia::as_text {
	std::string_view take_word(std::string_view& left); // off the front, up to the next space. a text in quotes is one word
	bool done(std::string_view left);                   // there's nothing left but spaces

	void write(std::string& out, bool value);
	void write(std::string& out, const std::string& value); // in quotes, and on one line
	void write(std::string& out, const char* value) = delete; // it would be a bool
	void write(std::string& out, const t_vec2& value);
	void write(std::string& out, const t_color& value);
	void write(std::string& out, const t_vec4& value);
	bool read(std::string_view& left, bool* value); // takes it off the front. when it's something else that's false, and nothing changes
	bool read(std::string_view& left, std::string* value);
	bool read(std::string_view& left, t_vec2* value);
	bool read(std::string_view& left, t_color* value);
	bool read(std::string_view& left, t_vec4* value);

	template<class T> concept t_number = (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>) || std::is_enum_v<T>;
	template<t_number T> void write(std::string& out, T value) { // as short as reads back the same
		char text[64];
		if constexpr (std::is_enum_v<T>)
			out.append(text, std::to_chars(text, text + sizeof(text), (std::underlying_type_t<T>)value).ptr);
		else
			out.append(text, std::to_chars(text, text + sizeof(text), value).ptr);
	}
	template<t_number T> bool read(std::string_view& left, T* value) {
		std::string_view after = left;
		const std::string_view word = take_word(after);
		auto number = [] { if constexpr (std::is_enum_v<T>) return std::underlying_type_t<T>(); else return T(); }();
		const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), number);
		if (word.empty() || error != std::errc() || end != word.data() + word.size())
			return false;
		*value = (T)number;
		left = after;
		return true;
	}

	template<class T> void write(std::string& out, const std::vector<T>& values) {
		if (values.empty())
			out += "none";
		for (size_t i = 0; i < values.size(); i++) {
			out.append(i > 0 ? 1 : 0, ' ');
			write(out, (const T&)values[i]);
		}
	}
	template<class T> bool read(std::string_view& left, std::vector<T>* values) { // all that's left
		std::vector<T> all;
		std::string_view after = left;
		if (std::string_view rest = left; take_word(rest) == "none")
			after = rest;
		for (T value{}; !done(after); all.push_back(std::move(value)), value = T())
			if (!read(after, &value))
				return false;
		*values = std::move(all);
		left = after;
		return true;
	}
	template<class T, size_t N> void write(std::string& out, const std::array<T, N>& values) {
		for (size_t i = 0; i < N; i++) {
			out.append(i > 0 ? 1 : 0, ' ');
			write(out, values[i]);
		}
	}
	template<class T, size_t N> bool read(std::string_view& left, std::array<T, N>* values) {
		std::array<T, N> all{};
		std::string_view after = left;
		for (T& value : all)
			if (!read(after, &value))
				return false;
		*values = std::move(all);
		left = after;
		return true;
	}

	template<class T> std::string of(const T& value) {
		std::string out;
		write(out, value);
		return out;
	}
	template<class T> bool is(std::string_view text, T* value) { // all of it
		T now = *value;
		if (!read(text, &now) || !done(text))
			return false;
		*value = std::move(now);
		return true;
	}

	// lines of "name = value" and comments, which begin with a #
	void write_name(std::string& out, std::string_view name); // in quotes when it has to be
	struct t_line {
		bool there = false; // otherwise it's a comment, or something that can't be read
		std::string name;
		std::string_view value; // what follows the =, without the spaces around it
	};
	t_line read_line(std::string_view line);
	std::string_view take_line(std::string_view& left); // off the front, with its end
}
