#pragma once
#include "../../ui/ui.h"

// the demo: celosia is a flower whose name comes from the greek word for burning, so it grows one. every number from 1 to
// a million is the seed of another one, and the whole window takes its colors from the one that's planted.
// each page is a file of its own
namespace demo {
	using namespace celosia;

	void looks();   // its themes and sizes, before the window is opened
	void images();  // the pictures it shows, before or after that
	void window();  // the whole window, what ui::render() is given
	void sidebar(); // the tabs on the left

	// the pages, in the order of their tabs. room is what the sidebar and the titlebar leave
	void bloom(const t_rect& room);     // the flower
	void sparks(const t_rect& room);    // up to 100,000 of them that form whatever is typed
	void fireworks(const t_rect& room); // a rhythm that's put together step by step, and shoots
	void seeds(const t_rect& room);     // a table with a million flowers
	void exhibits(const t_rect& room);  // what a shader does next to its code
	void wear();                        // puts it on the widgets, when that's picked there
	void undress();
	void look(const t_rect& room);      // themes, colors, glass
	inline constexpr const char* pages[] = { "Bloom", "Sparks", "Fireworks", "Seeds", "Shaders", "Look" };
	void go_to(const char* page);

	// time for what the demo moves by itself. it stands still while the window isn't in front, and for who wants less motion
	float step();  // seconds since the last frame, 0 while it stands still
	double now();  // all of them added up
	void moves();  // called by what's moving, so there's a next frame

	// a panel of glass over whatever the page shows, that scrolls when it's too small for what's in it
	void begin_panel(const char* name, const t_rect& rect);
	void end_panel();
	void heading(const char* text, float size, bool shines = false); // in bold, that tall
	void faint(const char* text);              // a line that isn't as important, it wraps
	bool main_button(const char* label, float width = 0.f); // the one that matters most, it burns. as wide as there's room
	t_typeface* big(float size);               // the bold font


	// a wave that bends everything in the window, from there
	void shake(t_vec2 from, float strength = 1.f);
	void draw_wave(); // over everything else

	// ctrl+k: everything that can be done, found by typing a part of it
	void open_actions();
	void actions();
	void sleepless(const t_rect& rect); // what the last frames took, or that it rests
}
