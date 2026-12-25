#pragma once
#include "../types.h"
#include <string_view>
#include <vector>

// text from right to left and scripts whose letters join or change with the ones around them (arabic, hebrew, hindi, thai...),
// with the CELOSUI_SCRIPTS cmake setting. sheenbidi says in which order it's drawn, harfbuzz which glyphs and where. all other
// text never gets here, it's still drawn a character at a time

struct ImFontAtlas;

namespace celosia::resources::shaping {
	struct t_glyph {
		unsigned int c; // for t_typeface::FindGlyph()
		float x, y;     // from the left of its line and its top
	};
	struct t_part { // what stays together: a character, or several that became one glyph
		int begin, end;    // in the text
		float left, right; // in its line
		bool back;         // goes from right to left
		int glyphs;        // the first of its own in t_layout, up to the next part's
	};
	struct t_line {
		int begin, end;       // without the spaces it broke after
		int glyphs, glyphs_end, parts, parts_end; // in t_layout, parts are from left to right
		float x, width;       // x: lines from right to left end where the widest one does
		bool back;            // its paragraph goes from right to left
	};
	struct t_layout { // of a font at the size it has, scaled after
		std::vector<t_line> lines;
		std::vector<t_glyph> glyphs;
		std::vector<t_part> parts;
		float width = 0.f;

		float place(const t_line& line, int i) const; // where the cursor is before the character at i
		float at(const t_line& line, float x) const;  // the other way around, it isn't whole inside of a character
	};
	enum e_direction { automatic, to_right, to_left }; // of a paragraph, automatic goes by its first letter. one without any goes like the ui

	bool needed(const char* text, const char* end); // there's something in it that can't be drawn a character at a time. never without CELOSUI_SCRIPTS
	bool goes_left(std::string_view paragraph, bool without_letters); // by its first letter. numbers, signs and emoji aren't any, without_letters is for one that has nothing else
	const t_layout& layout(t_typeface* font, std::string_view text, float wrap_width = 0.f, e_direction direction = automatic); // kept while it's used, until the next one is asked for
	struct t_span { int end; t_typeface* font; float room; bool apart; }; // the text up to end is in that font, with some room left and right of all of it. apart: it goes from left to right whatever is around it, like code does
	const t_layout& layout(const t_span* spans, int count, std::string_view text, float wrap_width = 0.f, e_direction direction = automatic); // the same for one in several fonts. glyphs are from the top of a line of their own
	void draw(t_drawlist* drawlist, t_typeface* font, float scale, t_vec2 pos, t_rgba color, const t_vec4& clip, const t_layout& layout, bool cut); // cut: at the clip rect, instead of leaving that to the gpu
	void draw_parts(t_drawlist* drawlist, t_typeface* font, t_vec2 pos, t_rgba color, const t_vec4& clip, const t_layout& layout, const t_line& line, int from, int to); // only those of its parts, that are in this font. pos: of the line, for it

	// for fonts.cpp:
	void install(ImFontAtlas* atlas);
	void new_frame();
	void clear(); // the numbers of the glyphs aren't the same anymore, or a font changed

	// what fonts.cpp has for it:
	struct t_source { // the font a character comes from
		int face = -1; // none has it
		const unsigned char* data = nullptr;
		int data_size = 0;
		float em = 0.f;     // the size it's drawn at
		bool bold = false;  // that it's made
	};
	t_source source(t_typeface* font, unsigned int c);
	unsigned int glyph(int face, unsigned int index); // its number, for t_typeface::FindGlyph()
	unsigned int word(t_typeface* font, std::string_view text); // the same for one that windows put together and drew, 0 when it can't
}
