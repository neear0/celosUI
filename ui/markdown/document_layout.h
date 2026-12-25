#pragma once
#include "../ui.h"
#include "../resources/shaping.h"
#include "markdown.h"

// where everything in a document goes when it's as wide as there's room: its lines, its tables, and the links and buttons in it.
// widgets::markdown() draws that and lets it be used. all in whole pixels from the top left, also for what's read from the right

namespace celosia::markdown {
	struct t_face { // a font at the size it's used in
		t_typeface* font = nullptr;
		float size = 0.f;     // the height of a line
		float baseline = 0.f; // from its top to where the characters stand
	};
	enum e_face { text_face, bold_face, italic_face, bold_italic_face, code_face, face_count };

	enum e_run { code_run = -1, tab_run = -2 }; // code on its own has no runs
	struct t_piece { // of a line, all of it looks the same
		int begin, end;             // in the document's text
		float x, width;             // with the room there is around code
		int run;                    // in the document's, or one of these
		int part = 0, part_end = 0; // of a shaped line, in its shaping::t_layout
	};
	struct t_line {
		int begin, end;            // in the text, without the spaces it broke after
		float x, width;
		float y, height, baseline; // baseline: from y
		int pieces, pieces_end;    // from left to right. code on its own mostly has none, all of the line is one then
		int level = 0;             // of a heading, 0 is all other text
		unsigned char style = 0;   // on top of its runs'. the head of a table is bold
		int shaped = -1;           // in t_layout::shaped, when it isn't drawn a character at a time
	};
	struct t_shaped { // a text with lines like that, see shaping.h
		int begin, end, runs, runs_end, level; // without runs it's code
		unsigned char style;
		float width;                           // that it wraps at
		bool back;                             // it's read from the right
		int line;                              // its first one
	};
	struct t_row { float y, height; };                         // of a table, with the room around what's in it
	struct t_column { float x, width; int lines, lines_end; }; // of a row, the same
	enum e_stop { copy_code = -1, open_fold = -2 };            // buttons
	const char* fold_text(const t_block& fold);                // "12 unchanged lines"
	struct t_stop { int link, block; int rects, rects_end; };  // what the keyboard goes to: a link, which can go on in another line, or one of these
	struct t_picture {
		int link;
		t_texture texture; // of an image
		t_vec2 size;
		std::string file;  // the path of one that isn't
		bool there() const { return texture || (!file.empty() && size.x > 0.f); }
	};

	struct t_box { // where a block is
		float x = 0.f, width = 0.f, y = 0.f, height = 0.f; // with the edge of code and of a table
		float header = 0.f;  // of code: how much of it the name of its language takes
		float used = 0.f;    // how wide everything up to here is
		int group = -1;      // the outermost list or quote it's in
		bool back = false;   // that begins on the right
		int places = 0;      // how many there were before it, the ones from there on begin with it
		int lines = 0, lines_end = 0, stops = 0, stops_end = 0;
		int rows = 0, columns = 0, pieces = 0, rects = 0, shaped = 0, pictures = 0; // the first ones that are its own
	};

	struct t_sheet { // code that's all on one, like a diff: its blocks have nothing around them and are right under each other, with room on the left for the numbers and signs of the lines
		bool on = false;
		int digits = 0; // of the numbers, 0 for none
		bool signs = false;
		bool opens = true; // its folds can be opened, the rest always can
		bool operator==(const t_sheet&) const = default;
	};

	struct t_layout {
		std::vector<t_box> boxes;      // one for each block
		std::vector<t_line> lines;
		std::vector<t_piece> pieces;
		std::vector<t_shaped> shaped;
		std::vector<t_row> rows;
		std::vector<t_column> columns; // of one row after the other
		std::vector<t_stop> stops;
		std::vector<t_rect> rects;
		std::vector<t_picture> pictures;
		std::string folder;            // where the files of pictures are, null when there are none
		resources::pictures::t_picture (*read)(const resources::pictures::t_from& from, t_vec2 shown) = nullptr;
		std::vector<float> indents;    // of what's in each place, from the side it begins on
		float width = -1.f;            // what it's laid out for
		t_sheet sheet;
		float numbers_end = 0.f, signs = 0.f, code_begins = 0.f; // on a sheet, from its left

		void changed(int block) { ready = smaller(ready, block); } // that one and what's after it, see t_document::read()
		void update(const t_document& document, float width, bool from_right, const t_sheet& sheet = {}); // makes what isn't there. all of it when the width, the fonts or the look are others
		float height() const { return boxes.empty() ? 0.f : boxes.back().y + boxes.back().height; }
		float used() const { return boxes.empty() ? 0.f : boxes.back().used; }

		const t_face& face(int level, unsigned char style);
		const t_face& face(const t_document& document, const t_line& line, const t_piece& piece) { return piece.run < 0 ? face(0, code) : face(line.level, document.runs[piece.run].style | line.style); }
		const resources::shaping::t_layout& shape(const t_document& document, const t_shaped& what);
		const resources::shaping::t_line& shaped_line(const resources::shaping::t_layout& all, const t_line& line) const { return all.lines[(int)(&line - lines.data()) - shaped[line.shaped].line]; }

		int block_at(float y) const; // the one there, or the next one. how many there are when there's none
		std::pair<int, int> lines_at(const t_document& document, int block, t_vec2 pos) const; // of a block, or of what's in a table there
		float place(const t_document& document, const t_line& line, int i); // where the character at i begins
		int at(const t_document& document, const t_line& line, float x, int* under); // the place between two characters that's closest to x. under: the one that's there
		const std::vector<t_vec2>& parts(const t_document& document, const t_line& line, int from, int to); // from where to where the characters between them go. those can be several places in a line that goes both ways
	private:
		void place_columns();
		int ready = 0; // how many boxes are as they should be
		t_face faces[7][face_count];
		std::vector<t_vec2> parts_found;
		struct t_made_with {
			const t_typeface* font = nullptr;
			int fonts_version = -1;
			float font_size = 0.f, scale = 0.f;
			bool from_right = false;
			style::themes::t_font fonts[4];
			style::t_look::t_markdown look;
		} made_with;
		bool same_as_made(bool from_right) const;
	};
}
