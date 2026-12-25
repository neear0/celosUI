#pragma once
#include <string>
#include <string_view>
#include <vector>

// a text written in markdown, read into blocks that go one under the other. widgets::markdown() lays them out and draws them.
// it goes by commonmark's rules (spec.commonmark.org), with github's tables, strikethrough, task lists and links without
// brackets. html isn't made into anything, it's shown the way it's written
//
// a text that got longer is read on from its last line. so one that's still being written costs what was added to it, however
// long it is by then
namespace celosia::markdown {
	enum e_style : unsigned char { bold = 1 << 0, italic = 1 << 1, struck = 1 << 2, code = 1 << 3 };
	inline constexpr std::string_view no_description = "\xEF\xBF\xBC"; // the character for something that isn't one
	struct t_run { // of text that looks the same
		int begin, end;    // in t_document::text
		int link, picture; // in t_document::links, -1 for none. what a picture's says is the description of it, or no_description
		unsigned char style;
	};
	struct t_link { int address, title, end; }; // in t_document::details, each up to the next
	struct t_cell { int begin, end, runs, runs_end; };
	enum class e_align : unsigned char { none, left, middle, right };

	enum class e_block : unsigned char { paragraph, heading, code, table, rule, html, fold }; // fold: rows lines that aren't there, of a diff those that didn't change
	struct t_block {
		e_block kind = e_block::paragraph;
		unsigned char level = 0;            // of a heading, 1 to 6. of a fold, 1 when it's the rest
		bool gap = false;                   // there's an empty line before it
		int place = -1;                     // the innermost quote or list item it's in, in t_document::places
		int source = 0;                     // where it begins in what was read
		int begin = 0, end = 0;             // what it says, in t_document::text. an item with nothing in it has a paragraph that says nothing
		int runs = 0, runs_end = 0;         // of a paragraph or a heading, they cover all of it
		int cells = 0, rows = 0;            // of a table, its first row is the head
		int columns = 0, columns_end = 0;   // in t_document::columns
		int language = 0, language_end = 0; // of code, in t_document::details
	};
	struct t_place { // what blocks are in: a quote, or an item of a list
		int parent = -1;
		bool quote = false;
		char marker = 0; // of an item: - * + for a bullet, . or ) after a number
		int number = 0;  // counted on from the first one in the list
		int list = -1;   // the first item of the list it's in
		enum e_task : unsigned char { no_task, to_do, done } task = no_task;
	};

	struct t_document {
		std::string text; // all that it says, with a newline after each block. the cells of a table have a tab between them, its rows a newline
		std::vector<t_block> blocks;
		std::vector<t_place> places;
		std::vector<t_run> runs;
		std::vector<t_cell> cells;
		std::vector<e_align> columns;
		std::vector<t_link> links;
		std::string details;

		// all of it, or on from where it changed. returns the first block that isn't what it was, how many there are when all of them are.
		// growing: more of it is coming. what's only begun at its end is taken for what it's going to be then: "some **bo" is bold
		// already, and a line that doesn't say anything yet, like "-" or "``", isn't there
		int read(std::string_view source, bool growing = false);

		std::string_view address(int link) const { return std::string_view(details).substr(links[link].address, links[link].title - links[link].address); }
		std::string_view title(int link) const { return std::string_view(details).substr(links[link].title, links[link].end - links[link].title); }
		std::string_view language(const t_block& block) const { return std::string_view(details).substr(block.language, block.language_end - block.language); }

		// what it takes to read on, see read.cpp
		struct t_open { // a list, a quote or an item that lines still go to
			enum e_kind : unsigned char { list, quote, item } kind;
			char marker;
			bool empty;  // an item with nothing in it yet
			int content; // how far what's in an item is indented, for a list the number of its last one
			int place;   // for a list its first item
		};
		struct t_line { int begin, end, spaces; }; // of the source, spaces: what a tab before it still stands for
		struct t_leaf {                            // the block they go to
			enum e_kind : unsigned char { none, text, fence, indented, html, table } kind = none;
			bool gap = false;
			bool first = false;     // of the item it's in
			char marker = 0;        // of a fence
			int length = 0, indent = 0;
			int ends = 0;           // which of the rules' seven kinds of html it is, they end differently
			int source = 0;
			int info = 0, info_end = 0; // what's behind a fence, in the source
			int columns = 0;
		};
		struct t_definition { // of links that go by a name
			std::string label, address, title;
			bool operator==(const t_definition&) const = default;
		};
		struct t_point { // where a line begins, and how much there was of everything
			int at = 0;
			std::vector<t_open> open;
			t_leaf leaf;
			std::vector<t_line> lines; // of the leaf
			bool gap = false;
			int gap_in = -1; // the innermost quote the empty line is in
			int blocks = 0, places = 0, columns = 0, definitions = 0;
			int text = 0, runs = 0, cells = 0, links = 0, details = 0;
		} last; // the last line
		std::string source;
		bool growing = false;
		std::vector<t_definition> definitions;
		std::vector<int> by_label; // the definitions in the order of their labels
	};

	// read_text.cpp, for read.cpp:
	void read_text(t_document& to, std::string_view raw, bool growing); // what's in a paragraph, a heading or a cell, on to the end of text and runs
	int read_definition(std::string_view raw, t_document::t_definition* definition); // how much of raw the one takes that it starts with, 0 when it doesn't
	void read_word(std::string_view raw, std::string* to); // the first one, up to a space
	int tag_length(std::string_view raw); // of the html tag it starts with, 0 when it doesn't
}
