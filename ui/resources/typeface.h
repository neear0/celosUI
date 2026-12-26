#pragma once

#include "../render/draw_list.h"
#include <array>
#include <memory>

// a font at a size, from resources::fonts::get(). text is measured and wrapped here the way it's drawn: render::text and
// core::drawlist()->text() are what widgets use

namespace celosia {
	struct t_character { // where it is in the fonts' texture, and how it's drawn at the font's size
		float advance = 0.f;    // to the next one
		t_vec2 min, max;        // from where the pen is, and the top of the line
		t_vec2 uv_min, uv_max;
		bool visible = false;   // there's something to draw
		bool colored = false;   // it has colors of its own, the text's doesn't matter
	};

	struct t_characters { // the ones a font has drawn so far
		static constexpr unsigned int first_ones = 0x300; // are looked up right away, the others by a page of 256
		std::array<float, first_ones> advances;           // -1 for one that isn't there yet
		t_buffer<t_character> all;

		t_characters() { clear(); }
		void clear();
		void add(unsigned int c, const t_character& character);
		const t_character* find(unsigned int c) const { // null when it isn't there yet
			const unsigned int page = c >> 8;
			const int at = c < first_ones ? places[c] : page < pages.size() && pages[page] ? (*pages[page])[c & 0xFF] : -1;
			return at >= 0 ? &all[at] : nullptr;
		}
	private:
		std::array<int, first_ones> places;               // in all
		std::vector<std::unique_ptr<std::array<int, 256>>> pages;
	};

	struct t_typeface {
		float size = 1.f; // the height of a line, in pixels

		// one that text::next() read, drawn into the texture if it wasn't. good until the next one is drawn
		const t_character& character(unsigned int c) const;
		float advance(unsigned int c) const { return c < t_characters::first_ones && characters.advances[c] >= 0.f ? characters.advances[c] : character(c).advance; }

		// text up to end, or to its 0 when that's null. scaled to another line height, 0 is its own. lines break at wrap_width, 0 is only at a newline
		t_vec2 measure(const char* text, const char* end = nullptr, float height = 0.f, float wrap_width = 0.f) const;
		const char* wrap(const char* text, const char* end, float width) const; // where the first line that's wider ends, end when none is. the spaces it breaks after are still to come
		void draw(t_drawlist* drawlist, const t_vec2& pos, t_rgba color, const char* text, const char* end, float height, float wrap_width, const t_rect& clip, bool cut) const; // t_drawlist::text() calls it. cut: letters at the clip rect, or it's only what's out of it that's left out

		t_characters characters;

		// dear imgui's names, see old_names.h
		t_vec2 CalcTextSizeA(float height, float, float wrap_width, const char* text, const char* end = nullptr) const { return measure(text, end, height, wrap_width); }
		float GetCharAdvance(unsigned int c) const { return advance(c); }
	};

	namespace resources::fonts {
		struct t_atlas { // the texture that all fonts have their characters in
			t_texture texture = nullptr; // another one when it had to grow
			int version = 0;             // another number when what's in it has another place now
			t_vec2 white;                // a white pixel, for shapes
			t_vec4 lines[widest_line + 1]; // and lines of every width
		};
		inline t_atlas atlas;

		// what fonts.cpp does for this:
		void load(t_typeface* font, unsigned int c); // adds it to its characters
		inline bool joins = false;                   // emoji can be several characters drawn as one
		int join(const char* text, const char* end, unsigned int* c); // how long the one is that text starts with, 0 when it doesn't
	}
}
