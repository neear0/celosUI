#pragma once

#include "pages.h"

// what can be found out about one thing in the app's window: which values of the theme it's drawn with, and where in the app's
// code it's made
namespace celosia::tools {
	struct t_code_place {
		std::string file; // with its folders
		int line = 0;
		std::string function;
	};
	std::vector<void*> call_stack();                                           // the addresses of what's being called right now, the innermost first
	std::vector<t_code_place> places_in_app(const std::vector<void*>& stack);  // of the app's own functions among them. empty when the program doesn't know, as in a release build. it reads the program's debug info, which can take a second, so it's for another thread

	bool open_in_editor(const t_code_place& place); // with the command in CELOSUI_EDITOR, like "code -g {file}:{line}". false when there's none

	struct t_inspected {
		t_id node = 0;                  // in accessibility::tree(), 0 is none
		bool there = false;             // it was in the frame that was looked at
		bool tried = false;             // the app's frames come from ui::build(), only that builds some to try things out
		bool looked = false;            // values has all of them
		t_id drawn_by = 0;              // the thing itself, or what it's in or on when that draws it
		bool filled = false;            // it only holds others, values are those of everything in it
		std::vector<int> values;        // of style::themes::values(): with another one it looks different right now
		std::vector<const char*> shaders; // of an app's own that it's drawn with
		bool placed = false;            // code has them
		std::vector<t_code_place> code; // the innermost function first
	};
	// both inside of a t_there. the app's next frames find it out, some of them are only built for that and nobody sees them
	void inspect(t_id node); // again when it's the same one, 0 ends it
	const t_inspected& inspected();
}
