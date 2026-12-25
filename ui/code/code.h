#pragma once
#include <string_view>
#include <vector>

// what the words in a program are, for coloring them: keywords, the names of types and functions, texts, comments. it knows the
// languages that are written the most (languages.cpp), and an app can add its own
//
// it's read a line at a time, and what goes on in the next line, like a long comment, is in t_state. so a text that grows is read
// on from its last line
namespace celosia::code {
	enum class e_kind : unsigned char {
		plain,
		keyword,
		type,
		function,
		text,     // in quotes
		value,    // a number, true or null
		comment,
		special,  // #include, @decorators, $variables
		count
	};
	struct t_part { int begin, end; e_kind kind; }; // what's plain isn't in one

	enum e_rule : unsigned long long { // what's different from most languages
		hash_lines = 1 << 0,      // a line can begin with #include or the like
		hash_attributes = 1 << 1, // #[...]
		at_names = 1 << 2,        // @name is special
		dollar_names = 1 << 3,    // so is $name
		colon_names = 1 << 4,     // and :name
		slash_names = 1 << 5,     // and \name
		dollar_letters = 1 << 6,  // a name can have a $ in it
		dash_letters = 1 << 7,    // or a -
		end_marks = 1 << 8,       // or a ? or ! at its end
		any_case = 1 << 9,        // IF is the same as if
		big_types = 1 << 10,      // Names like this are types
		typed_names = 1 << 11,    // t_vec2 size: the first of two names is a type
		angle_types = 1 << 12,    // so is one with <...> after it
		path_types = 1 << 13,     // or ::
		nested_comments = 1 << 14,
		spaced_comments = 1 << 15, // they only begin after a space
		one_letter = 1 << 16,     // what's in '' is a character. one alone isn't the beginning of a text then
		raw_prefix = 1 << 17,     // R"x(...)x"
		hash_texts = 1 << 18,     // r#"..."#, or #"..."#
		regular = 1 << 19,        // /.../ is a regular expression
		code_in_texts = 1 << 20,  // `...${code}...`
		tags = 1 << 21,           // <div> in the middle of the code
		keys = 1 << 22,           // "...": is a name
		commands = 1 << 23,       // the first word is what's run, like in a shell. texts can have several lines and $names in them
		first_names = 1 << 24,    // the first word of a line, with what it's for after it
		here_texts = 1 << 25,     // <<END up to a line that says END
		doubled_quotes = 1 << 26, // a quote in a text is written twice, a backslash is just a character
		dollar_in_texts = 1 << 27, // "$name ${code}". with dollar_names it's always so
		hash_in_texts = 1 << 28,  // "#{code}"
		slash_in_texts = 1 << 29, // "\(code)"
		letter_quotes = 1 << 30,  // qw(...) and s/.../.../ in perl, %w[...] in ruby
		bracket_texts = 1ull << 31, // [[...]] and [==[...]==], a comment when what one begins with is before it
		slash_lines = 1ull << 32, // each line of a long text begins with two backslashes
		code_after_dollar = 1ull << 33, // "$(code)"
		percent_names = 1ull << 34, // %name% and %1 are special, and a line that begins with :name is one that's jumped to
		prompts = 1ull << 35,     // only what's after a $ or a >>> is code, the other lines are what it printed
		only_calls = 1ull << 36,  // what comes after def can also be a variable, a function has a ( after its name
	};
	enum class e_reader : unsigned char { usual, markup, css, yaml, settings, make, docker, php, markdown, diff }; // the ones that aren't like the others have their own

	struct t_language { // all of these are words with spaces between them
		std::string_view names;                   // what it's called, and what its files end with: "cpp c++ h"
		std::string_view keywords, types, values; // values: true, null and the like
		std::string_view names_too;               // more keywords, that can also be names: type, from. they're left alone where they're used like one
		std::string_view comments;                // what one begins with, up to the end of the line: "// #"
		std::string_view long_comments;           // what one begins and ends with: "/* */"
		std::string_view quotes = "\" '";         // around a text on one line
		std::string_view long_texts;              // what one on several lines begins and ends with: "\"\"\" \"\"\""
		std::string_view raw_texts;               // the same, for the ones in which a backslash is just a character
		std::string_view characters;              // what's before a single character that isn't in quotes: ?a
		unsigned long long rules = 0;
		e_reader reader = e_reader::usual;
	};
	int add(const t_language& language); // it's found before the ones that are there. what the strings point to has to stay
	int find(std::string_view name);     // by one of its names, or by a file's name or path. -1 when it isn't known

	struct t_state { // at the end of a line, what's still going on there
		char ends[20] = {};            // what the comment or the text it's in ends with, empty when it isn't in one
		e_kind kind = e_kind::plain;   // which one of the two
		unsigned char how = 0;         // see read_code.cpp
		unsigned char depth = 0;       // comments in that comment
		unsigned char level = 0;       // how many of these it's in: texts and tags with code in them
		struct t_level {
			unsigned char in = 0, open = 0; // see read_code.cpp, and how many brackets or tags are open
			bool operator==(const t_level&) const = default;
		} levels[8];
		short inside = -1;             // another language in this one, like the script in a page
		short indent = -1;             // of what a text belongs to in yaml
		short fence = 0, fenced = -1;  // in markdown: how many ` the code it's in began with, less than 0 for ~, and its language
		bool page = false;             // around the code in php
		bool operator==(const t_state&) const = default;
	};
	void read(std::string_view line, int language, t_state* state, int offset, std::vector<t_part>* to); // on to the end of to. offset is added to where they are
	void read_all(std::string_view text, int language, int offset, std::vector<t_part>* to);             // all of its lines

	// languages.cpp, for read_code.cpp:
	struct t_words { // a language's, and what each of its characters can be
		enum e_letter : unsigned char { other, blank, letter, digit, quote, opens, closes, hash, at, dollar, colon, backslash, slash, less };
		struct t_entry {
			const char* word;
			unsigned char length;
			e_kind kind;
			e_kind next = e_kind::plain; // what the name after it is, a type after class
			bool loose = false;          // it can be a name too, like type and from
		};
		t_language of;
		e_letter letters[256];
		bool in_names[256];                     // a letter, a digit, and what else its names can have
		bool in_texts[256];                     // something special can begin with it in a text, like the $ of $name
		bool may_begin[256];                    // a comment or a long text
		std::vector<t_entry> table;             // its size is a power of two
		unsigned int lengths[128] = {};         // of the words that begin with a character, a bit for each. most names are ruled out by it
		struct t_pair { std::string_view begin, end; bool raw; };
		std::vector<std::string_view> comments;
		std::vector<t_pair> long_comments, long_texts;
		const t_entry* look_up(std::string_view word) const; // null when it isn't one of its words
		e_kind kind_of(std::string_view word) const {
			const t_entry* found = look_up(word);
			return found ? found->kind : e_kind::plain;
		}
	};
	const t_words& words(int language);
}
