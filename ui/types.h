#pragma once

#include <cmath>
#include <cstddef>

// the types everything in celosia is made of: positions, colors, rectangles and ids. Dear ImGui's names for them (ImVec2, ImVec4,
// ImColor, ImRect, ImGuiID, ImU32, ImTextureID, ImDrawList, ImFont) are the same types, see old_names.h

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
		t_vec4 Value; // red, green, blue and alpha
		constexpr t_color() = default;
		constexpr t_color(float r, float g, float b, float a = 1.f) : Value(r, g, b, a) {}
		constexpr t_color(int r, int g, int b, int a = 255) : Value((float)r * (1.f / 255.f), (float)g * (1.f / 255.f), (float)b * (1.f / 255.f), (float)a * (1.f / 255.f)) {}
		constexpr t_color(const t_vec4& color) : Value(color) {}
		constexpr t_color(t_rgba color) : t_color((int)(color & 0xFF), (int)(color >> 8 & 0xFF), (int)(color >> 16 & 0xFF), (int)(color >> 24)) {}
		static t_color HSV(float h, float s, float v, float a = 1.f); // hue, saturation and value, all up to 1
		constexpr operator t_vec4() const { return Value; }
		constexpr operator t_rgba() const { return byte(Value.x) | byte(Value.y) << 8 | byte(Value.z) << 16 | byte(Value.w) << 24; }
	private:
		static constexpr t_rgba byte(float value) { return (t_rgba)((value < 0.f ? 0.f : value > 1.f ? 1.f : value) * 255.f + 0.5f); }
	};

	struct t_rect {
		t_vec2 Min, Max; // the upper left and the lower right corner
		constexpr t_rect() = default;
		constexpr t_rect(const t_vec2& min, const t_vec2& max) : Min(min), Max(max) {}
		constexpr t_rect(const t_vec4& v) : Min(v.x, v.y), Max(v.z, v.w) {}
		constexpr t_rect(float x1, float y1, float x2, float y2) : Min(x1, y1), Max(x2, y2) {}

		constexpr t_vec2 GetCenter() const { return { (Min.x + Max.x) * 0.5f, (Min.y + Max.y) * 0.5f }; }
		constexpr t_vec2 GetSize() const { return Max - Min; }
		constexpr float GetWidth() const { return Max.x - Min.x; }
		constexpr float GetHeight() const { return Max.y - Min.y; }
		constexpr float GetArea() const { return GetWidth() * GetHeight(); }
		constexpr t_vec2 GetTL() const { return Min; } // top left and so on
		constexpr t_vec2 GetTR() const { return { Max.x, Min.y }; }
		constexpr t_vec2 GetBL() const { return { Min.x, Max.y }; }
		constexpr t_vec2 GetBR() const { return Max; }
		constexpr t_vec4 ToVec4() const { return { Min.x, Min.y, Max.x, Max.y }; }
		constexpr bool IsInverted() const { return Min.x > Max.x || Min.y > Max.y; }
		constexpr bool Contains(const t_vec2& p) const { return p.x >= Min.x && p.y >= Min.y && p.x < Max.x && p.y < Max.y; }
		constexpr bool Contains(const t_rect& r) const { return r.Min.x >= Min.x && r.Min.y >= Min.y && r.Max.x <= Max.x && r.Max.y <= Max.y; }
		constexpr bool ContainsWithPad(const t_vec2& p, const t_vec2& pad) const { return t_rect(Min - pad, Max + pad).Contains(p); }
		constexpr bool Overlaps(const t_rect& r) const { return r.Min.y < Max.y && r.Max.y > Min.y && r.Min.x < Max.x && r.Max.x > Min.x; }

		constexpr void Add(const t_vec2& p) { Add(t_rect(p, p)); } // grows to have it in it
		constexpr void Add(const t_rect& r) { Min = smaller(r.Min, Min); Max = bigger(r.Max, Max); }
		constexpr void Expand(float amount) { Expand(t_vec2(amount, amount)); }
		constexpr void Expand(const t_vec2& amount) { Min -= amount; Max += amount; }
		constexpr void Translate(const t_vec2& by) { Min += by; Max += by; }
		constexpr void TranslateX(float by) { Min.x += by; Max.x += by; }
		constexpr void TranslateY(float by) { Min.y += by; Max.y += by; }
		constexpr void ClipWith(const t_rect& r) { Min = bigger(Min, r.Min); Max = smaller(Max, r.Max); } // inverted when they don't overlap
		constexpr void ClipWithFull(const t_rect& r) { Min = smaller(bigger(Min, r.Min), r.Max); Max = smaller(bigger(Max, r.Min), r.Max); } // empty then
		void Floor() { Min = { std::trunc(Min.x), std::trunc(Min.y) }; Max = { std::trunc(Max.x), std::trunc(Max.y) }; }
	private:
		static constexpr t_vec2 smaller(const t_vec2& a, const t_vec2& b) { return { a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y }; }
		static constexpr t_vec2 bigger(const t_vec2& a, const t_vec2& b) { return { a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y }; }
	};

	constexpr bool operator==(const t_rect& a, const t_rect& b) { return a.Min == b.Min && a.Max == b.Max; }

	template<class T, size_t N> constexpr int count(const T (&)[N]) { return (int)N; } // of an array, for what takes a list and how long it is
}

using ImVec2 = celosia::t_vec2;
using ImVec4 = celosia::t_vec4;
using ImColor = celosia::t_color;
using ImRect = celosia::t_rect;
