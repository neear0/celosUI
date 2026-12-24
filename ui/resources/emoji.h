#pragma once
#include <string_view>
#include <vector>

// emoji that are put together from several characters: families, flags, skin tones, the digits with a box around them. fonts.cpp
// draws them as one when they're in color

namespace celosia::resources::emoji {
	constexpr int longest = 16; // characters in one, a kiss with two skin tones has 10
	bool may_start(unsigned int c);  // something put together, besides a digit
	bool in_color(unsigned int c);   // on its own, others only are with a variation selector (U+FE0F) after them
	const char* sequence(const char* text, const char* end, unsigned int (&codes)[longest], int* count); // the end of the one that starts at text, text when it's only one character

	std::string_view utf8(unsigned int c, char (&out)[4]);

	class t_joined { // what a font has for them, from its table for ligatures (GSUB)
	public:
		void read(std::vector<unsigned char> gsub) { table = std::move(gsub); }
		unsigned int find(const unsigned int* glyphs, int count) const; // the glyph for all of these, 0 when there's none
	private:
		unsigned int u16(size_t at) const { return at + 2 <= table.size() ? table[at] << 8 | table[at + 1] : 0; }
		unsigned int u32(size_t at) const { return u16(at) << 16 | u16(at + 2); }
		int covered(size_t coverage, unsigned int glyph) const; // its index, -1 when it isn't
		std::vector<unsigned char> table;
	};
}
