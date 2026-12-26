#pragma once
#include "document_layout.h"
#include "../code/code.h"
#include "../code/compare.h"
#include <memory>

// a document as it shows: drawn, used with the mouse and the keyboard, selected, copied and read out loud. that's the same for
// widgets::markdown(), code() and diff(), they only fill it in differently

namespace celosia::markdown {
	struct t_about { // a block of code, all of it is the caller's
		const std::vector<code::t_part>* parts = nullptr; // what its words are, for their colors
		const std::vector<code::t_span>* marks = nullptr; // words in it that stand out
		const std::vector<int>* lines = nullptr;          // where the lines begin, when they have numbers
		int source = 0;       // where the block begins in the text that those are about
		int number = 1;       // of the first one in lines
		static constexpr signed char by_line = 2, wrong = 3;
		signed char sign = 0; // 1: they were put in, -1: they were taken out. by_line: each of them begins with a + or a - when it was. wrong: there's a mistake in it
	};

	struct t_words_of_code { // of a text that can get longer, it's read on from its last line then
		// same: how much of it at its start is what it was the last time. begin: where the text is, for the parts. they go into to from the first one on
		void read(std::string_view text, size_t same, int language, int begin, size_t first, std::vector<code::t_part>* to);
	private:
		code::t_state state;            // after all but the last line
		size_t lines = 0, count = 0;    // how much of the text those are, and how many parts are in them
		int language = -1, begin = 0;
	};

	struct t_sources; // widgets/diff.cpp

	enum class e_shows : unsigned char { text, code, changes, patch }; // markdown(), code(), diff() or patch()
	struct t_view {
		e_shows shows = e_shows::text;
		t_document document;
		t_layout shown, measured;           // the second one is for layout::measure(), there it can have another width
		std::vector<t_about> about;         // of each block
		std::vector<std::pair<int, t_id>> nodes; // blocks and what they are in accessibility::tree(), only for tools::open()
		int keyboard = -1;                  // the stop it's on
		int asked = -1;                     // and the one its menu is about
		int copied = -1;                    // the block whose code was last
		double copied_at = 0.0;
		double last_used = 0.0;

		std::shared_ptr<t_sources> sources; // for code() and diff(), what it shows
		std::vector<code::t_part> parts;    // for markdown(), of all its code
		std::vector<size_t> first_part;     // of each block
		t_words_of_code words;              // of the last block of code, that's the one that gets longer
		std::string last_code;              // what it said

		t_view() = default;
		t_view(const t_view&) = delete;     // about points into it
		t_layout& layout() { return core::measuring() ? measured : shown; }
	};

	t_view& view(t_id id, e_shows shows);          // the one that was there in the last frames, or a new one
	void changed(t_view& view, t_id id, int block); // its document did, from that block on
	int show(t_view& view, t_id id, t_vec2 pos);    // after t_layout::update(), in the scope of the label. returns the stop that was pressed, -1 for none
	void menu(t_view& view, t_id id);               // after it: what a right click on it opens, or the menu key on a link
	std::string selected_text();                    // in whichever has something selected

	void read_code(t_view& view, int block);        // what the words in the document's code are, from that block on

	// draw_document.cpp, for show():
	struct t_drawing {
		t_drawlist* drawlist;
		t_vec2 pos;
		t_rect clip;
		int from, to;      // selected
		int hovered, held; // stops, -1 for none
	};
	void draw(t_view& view, int first, int last, const t_drawing& drawing); // those blocks
	void draw_copy(t_drawlist* drawlist, const t_rect& rect, bool hovered, bool held, bool copied, float shows);
}
