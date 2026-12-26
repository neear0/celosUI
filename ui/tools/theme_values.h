#pragma once

#include "pages.h"

// every value of the theme of the app's window in rows, to change while it runs. that shows right away, and stays until the app
// is closed or as a theme file, see "Themes in files" in the README
namespace celosia::tools {
	struct t_known_theme { // one the app had since the tools were opened first
		style::themes::t_theme start, now; // as it was, and with what's changed here
		t_color main;                      // the accent the user picked, for one that has none
	};

	class t_theme_values {
	public:
		struct t_row {
			const style::themes::t_value* value;
			std::string_view group, name; // of what it's called, "button" and "fill.hovered"
			std::string start, now;       // as text, a shader with its parameters
			std::string typed;            // what's in its text box, that isn't right until all of it is there
			bool wrong = false;
			style::t_tone tone;           // of a color or a tone
			t_vec4 color;                 // what that is in the app's window
			float numbers[2] = {};
			float most = 0.f;             // where the slider ends
			int digits = 0;               // after the point that it goes by

			bool colored() const { return value->kind == style::themes::value_color || value->kind == style::themes::value_tone; }
		};
		std::vector<t_row> rows;                 // in the order of style::themes::values()
		std::vector<std::pair<int, int>> groups; // the first of each, and one after its last
		int changed = 0;                         // so many of them
		const effects::t_shader* taken[std::size(style::themes::all_fills)] = {}; // what the app puts there itself in every frame, the theme's is gone right away then

		t_theme_values();
		void look();       // at what the app's window has, before the rows
		void draw_row(int index, bool full_name);
		void show_where(); // after them: when the name of one is held down, what's drawn with it blinks in the app
		void leave();

		void draw_shaders();                            // the rows of the ones on all widgets of a kind
		void pick(const style::themes::t_theme& theme); // for the app
		void put_all_back();
		bool change(const std::string& name, const std::string& to); // any value, also a shader's parameter. false when it can't be that

		static const std::vector<t_known_theme>& known();
		static int current();                                         // which of them the app has now
		static const std::vector<style::themes::t_theme>& built_in(); // what those were before anything was changed here
	private:
		int held = -1, blinking = -1; // the one whose name is held down, and that shows where it is meanwhile
		bool lit = false;             // right now
		int read_at = -1;             // the themes::version the rows are from, another page may have changed something
		double since = 0.0;

		void read(t_row& row);
		void change(t_row& row, const std::string& to);
		void set(const style::themes::t_theme& theme, bool keep = true);
		void blink(int row);

		void color(t_row& row);
		void text(t_row& row);
		void number(t_row& row);
		void two_numbers(t_row& row, int index);
		void font(t_row& row);
		void shader(t_row& row);
		void colors_to_pick(t_row& row);
	};
}
