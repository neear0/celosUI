#pragma once

#include <cmath>
#include <cstddef>

// the types everything in celosia is made of: positions, colors, rectangles and ids. Dear ImGui's names for them (ImVec2, ImVec4,
// ImColor, ImRect, ImGuiID, ImU32, ImTextureID, ImDrawList, ImFont) are the same types and their members go by the old names too, see
// old_names.h

namespace celosia {
	using t_id = unsigned int;    // of an item or a surface, see core::id()
	using t_rgba = unsigned int;  // a color packed into 8 bits each, red first
	using t_texture = void*;      // from platform::create_texture()
	struct t_drawlist;            // render/draw_list.h
	struct t_typeface;            // a font at a size, from resources::fonts::get(). see resources/typeface.h

	struct t_vec2 {
		float x = 0.f, y = 0.f;
		constexpr t_vec2() = default;
		constexpr t_vec2(float x, float y) : x(x), y(y) {}
		float& operator[](size_t i) { return i == 0 ? x : y; }
		float operator[](size_t i) const { return i == 0 ? x : y; }
	};

	struct t_vec4 {
		float x = 0.f, y = 0.f, z = 0.f, w = 0.f;
		constexpr t_vec4() = default;
		constexpr t_vec4(float x, float y, float z, float w) : x(x), y(y), z(z), w(w) {}
	};

	constexpr t_vec2 operator+(const t_vec2& a, const t_vec2& b) { return { a.x + b.x, a.y + b.y }; }
	constexpr t_vec2 operator-(const t_vec2& a, const t_vec2& b) { return { a.x - b.x, a.y - b.y }; }
	constexpr t_vec2 operator*(const t_vec2& a, const t_vec2& b) { return { a.x * b.x, a.y * b.y }; }
	constexpr t_vec2 operator/(const t_vec2& a, const t_vec2& b) { return { a.x / b.x, a.y / b.y }; }
	constexpr t_vec2 operator*(const t_vec2& a, float b) { return { a.x * b, a.y * b }; }
	constexpr t_vec2 operator/(const t_vec2& a, float b) { return { a.x / b, a.y / b }; }
	constexpr t_vec2 operator-(const t_vec2& a) { return { -a.x, -a.y }; }
	constexpr t_vec2& operator+=(t_vec2& a, const t_vec2& b) { return a = a + b; }
	constexpr t_vec2& operator-=(t_vec2& a, const t_vec2& b) { return a = a - b; }
	constexpr t_vec2& operator*=(t_vec2& a, const t_vec2& b) { return a = a * b; }
	constexpr t_vec2& operator/=(t_vec2& a, const t_vec2& b) { return a = a / b; }
	constexpr t_vec2& operator*=(t_vec2& a, float b) { return a = a * b; }
	constexpr t_vec2& operator/=(t_vec2& a, float b) { return a = a / b; }
	constexpr bool operator==(const t_vec2& a, const t_vec2& b) { return a.x == b.x && a.y == b.y; } // != comes with it
	constexpr t_vec4 operator+(const t_vec4& a, const t_vec4& b) { return { a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w }; }
	constexpr t_vec4 operator-(const t_vec4& a, const t_vec4& b) { return { a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w }; }
	constexpr t_vec4 operator*(const t_vec4& a, const t_vec4& b) { return { a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w }; }
	constexpr bool operator==(const t_vec4& a, const t_vec4& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }

	// from numbers up to 255, or floats up to 1
	struct t_color {
		union {
			t_vec4 value = {}; // red, green, blue and alpha
			t_vec4 Value;      // the old name for it, see old_names.h
		};
		constexpr t_color() = default;
		constexpr t_color(float r, float g, float b, float a = 1.f) : value{ r, g, b, a } {}
		constexpr t_color(int r, int g, int b, int a = 255) : value{ (float)r * (1.f / 255.f), (float)g * (1.f / 255.f), (float)b * (1.f / 255.f), (float)a * (1.f / 255.f) } {}
		constexpr t_color(const t_vec4& color) : value{ color } {}
		constexpr t_color(t_rgba color) : t_color((int)(color & 0xFF), (int)(color >> 8 & 0xFF), (int)(color >> 16 & 0xFF), (int)(color >> 24)) {}
		static t_color hsv(float h, float s, float v, float a = 1.f); // hue, saturation and value, all up to 1
		static t_color HSV(float h, float s, float v, float a = 1.f) { return hsv(h, s, v, a); }
		constexpr operator t_vec4() const { return value; }
		constexpr operator t_rgba() const { return byte(value.x) | byte(value.y) << 8 | byte(value.z) << 16 | byte(value.w) << 24; }
	private:
		static constexpr t_rgba byte(float value) { return (t_rgba)((value > 0.f ? value < 1.f ? value : 1.f : 0.f) * 255.f + 0.5f); }
	};

	struct t_rect {
		union { t_vec2 min = {}; t_vec2 Min; }; // the upper left corner, and its old name
		union { t_vec2 max = {}; t_vec2 Max; }; // the lower right one
		constexpr t_rect() = default;
		constexpr t_rect(const t_vec2& a, const t_vec2& b) : min{ a }, max{ b } {} // braces, windows has macros called min() and max()
		constexpr t_rect(const t_vec4& v) : min{ v.x, v.y }, max{ v.z, v.w } {}
		constexpr t_rect(float x1, float y1, float x2, float y2) : min{ x1, y1 }, max{ x2, y2 } {}

		constexpr t_vec2 center() const { return { (min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f }; }
		constexpr t_vec2 size() const { return max - min; }
		constexpr float width() const { return max.x - min.x; }
		constexpr float height() const { return max.y - min.y; }
		constexpr float area() const { return width() * height(); }
		constexpr t_vec2 top_right() const { return { max.x, min.y }; }
		constexpr t_vec2 bottom_left() const { return { min.x, max.y }; }
		constexpr bool inverted() const { return min.x > max.x || min.y > max.y; }
		constexpr bool contains(const t_vec2& p) const { return p.x >= min.x && p.y >= min.y && p.x < max.x && p.y < max.y; }
		constexpr bool contains(const t_rect& r) const { return r.min.x >= min.x && r.min.y >= min.y && r.max.x <= max.x && r.max.y <= max.y; }
		constexpr bool overlaps(const t_rect& r) const { return r.min.y < max.y && r.max.y > min.y && r.min.x < max.x && r.max.x > min.x; }

		constexpr void add(const t_vec2& p) { add(t_rect(p, p)); } // grows to have it in it
		constexpr void add(const t_rect& r) { min = lower(r.min, min); max = higher(r.max, max); }
		constexpr void expand(float amount) { expand(t_vec2(amount, amount)); }
		constexpr void expand(const t_vec2& amount) { min -= amount; max += amount; }
		constexpr void move(const t_vec2& by) { min += by; max += by; }
		constexpr void clip(const t_rect& r) { min = higher(min, r.min); max = lower(max, r.max); } // inverted when they don't overlap
		constexpr void clip_inside(const t_rect& r) { min = lower(higher(min, r.min), r.max); max = lower(higher(max, r.min), r.max); } // empty then

		// the old names, see old_names.h
		constexpr t_vec2 GetCenter() const { return center(); }
		constexpr t_vec2 GetSize() const { return size(); }
		constexpr float GetWidth() const { return width(); }
		constexpr float GetHeight() const { return height(); }
		constexpr float GetArea() const { return area(); }
		constexpr t_vec2 GetTL() const { return min; }
		constexpr t_vec2 GetTR() const { return top_right(); }
		constexpr t_vec2 GetBL() const { return bottom_left(); }
		constexpr t_vec2 GetBR() const { return max; }
		constexpr t_vec4 ToVec4() const { return { min.x, min.y, max.x, max.y }; }
		constexpr bool IsInverted() const { return inverted(); }
		constexpr bool Contains(const t_vec2& p) const { return contains(p); }
		constexpr bool Contains(const t_rect& r) const { return contains(r); }
		constexpr bool ContainsWithPad(const t_vec2& p, const t_vec2& pad) const { return t_rect(min - pad, max + pad).contains(p); }
		constexpr bool Overlaps(const t_rect& r) const { return overlaps(r); }
		constexpr void Add(const t_vec2& p) { add(p); }
		constexpr void Add(const t_rect& r) { add(r); }
		constexpr void Expand(float amount) { expand(amount); }
		constexpr void Expand(const t_vec2& amount) { expand(amount); }
		constexpr void Translate(const t_vec2& by) { move(by); }
		constexpr void TranslateX(float by) { move({ by, 0.f }); }
		constexpr void TranslateY(float by) { move({ 0.f, by }); }
		constexpr void ClipWith(const t_rect& r) { clip(r); }
		constexpr void ClipWithFull(const t_rect& r) { clip_inside(r); }
		void Floor() { min = { std::trunc(min.x), std::trunc(min.y) }; max = { std::trunc(max.x), std::trunc(max.y) }; }
	private:
		static constexpr t_vec2 lower(const t_vec2& a, const t_vec2& b) { return { a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y }; }
		static constexpr t_vec2 higher(const t_vec2& a, const t_vec2& b) { return { a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y }; }
	};

	constexpr bool operator==(const t_rect& a, const t_rect& b) { return a.min == b.min && a.max == b.max; }

	template<class T, size_t N> constexpr int count(const T (&)[N]) { return (int)N; } // of an array, for what takes a list and how long it is
}
