#pragma once

#include "types.h"
#include <bit>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

// the small things everything else is made with: numbers, colors, ids and characters

namespace celosia {
	// not min and max, those are macros once windows.h is there
	template<class T> constexpr T smaller(T a, T b) { return a < b ? a : b; }
	template<class T> constexpr T larger(T a, T b) { return a >= b ? a : b; }
	template<class T> constexpr T clamp(T value, T low, T high) { return value < low ? low : value > high ? high : value; }
	template<class T> constexpr T lerp(T a, T b, float t) { return (T)(a + (b - a) * t); }
	constexpr t_vec2 smaller(const t_vec2& a, const t_vec2& b) { return { smaller(a.x, b.x), smaller(a.y, b.y) }; }
	constexpr t_vec2 larger(const t_vec2& a, const t_vec2& b) { return { larger(a.x, b.x), larger(a.y, b.y) }; }
	constexpr t_vec2 clamp(const t_vec2& value, const t_vec2& low, const t_vec2& high) { return { clamp(value.x, low.x, high.x), clamp(value.y, low.y, high.y) }; }
	constexpr t_vec2 lerp(const t_vec2& a, const t_vec2& b, float t) { return { lerp(a.x, b.x, t), lerp(a.y, b.y, t) }; }
	constexpr t_vec2 lerp(const t_vec2& a, const t_vec2& b, const t_vec2& t) { return { lerp(a.x, b.x, t.x), lerp(a.y, b.y, t.y) }; }
	constexpr t_vec4 lerp(const t_vec4& a, const t_vec4& b, float t) { return { lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t), lerp(a.w, b.w, t) }; }
	constexpr float saturate(float value) { return value < 0.f ? 0.f : value > 1.f ? 1.f : value; }

	// to whole pixels
	constexpr float whole(float value) { return value > -8388608.f && value < 8388608.f ? (float)(int)value : value; } // towards 0. larger ones are always whole
	constexpr t_vec2 whole(const t_vec2& value) { return { whole(value.x), whole(value.y) }; }
	constexpr float rounded(float value) { return whole(value + 0.5f); }
	inline t_vec2 floored(const t_vec2& value) { return { floorf(value.x), floorf(value.y) }; }

	constexpr float length_squared(const t_vec2& v) { return v.x * v.x + v.y * v.y; }
	constexpr float length_squared(const t_vec4& v) { return v.x * v.x + v.y * v.y + v.z * v.z + v.w * v.w; }
	constexpr float dot(const t_vec2& a, const t_vec2& b) { return a.x * b.x + a.y * b.y; }
	inline constexpr float pi = 3.14159265358979323846f;

	constexpr t_rgba rgba(int r, int g, int b, int a = 255) { return (t_rgba)a << 24 | (t_rgba)b << 16 | (t_rgba)g << 8 | (t_rgba)r; }
	inline constexpr t_rgba white = 0xFFFFFFFF;
	constexpr t_rgba packed(const t_vec4& color) { return t_color(color); }
	// hue, saturation and value, all from 0 to 1 like the colors
	void to_hsv(float r, float g, float b, float& h, float& s, float& v);
	void from_hsv(float h, float s, float v, float& r, float& g, float& b);

	// ids. each one goes on from another, the seed. of "label###id" only what's from ### on counts, so the label can change
	t_id hash(std::string_view text, t_id seed = 0);
	t_id hash(const char* text, t_id seed = 0);
	t_id hash_number(uint32_t number, t_id seed = 0);
	t_id hash_bytes(const void* data, size_t size, t_id seed = 0);
	template<class T> t_id hash_of(const T& value, t_id seed = 0) { // of a number
		if constexpr (sizeof(T) == 4)
			return hash_number(std::bit_cast<uint32_t>(value), seed);
		else
			return hash_bytes(&value, sizeof(value), seed);
	}

	inline constexpr unsigned int last_character = 0x10FFFF; // unicode's
	inline constexpr unsigned int no_character = 0xFFFD;     // what stands for one that isn't valid
	// reads the character text starts with (utf-8) and returns how many bytes it is, at least one. what isn't valid comes back
	// as no_character
	int read_character(unsigned int* c, const char* text, const char* end);
	void write_character(std::string& to, unsigned int c); // at its end, as no_character when it isn't one or 0
	unsigned int small_letter(unsigned int c); // of a large one, the others stay as they are. latin, greek and cyrillic ones
	unsigned int large_letter(unsigned int c);
}
