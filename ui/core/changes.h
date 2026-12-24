#pragma once

#include <vector>

// what's different from the frame before, so that only those parts of the window are drawn again. an app builds every frame as a
// whole and doesn't have to say what's new, see changes.cpp
namespace celosia::core::changes {
	inline bool only = true; // draw only what changed. off, a frame is always drawn as a whole, it looks the same

	struct t_region { // a few rectangles, in framebuffer pixels
		static constexpr int most = 8;
		t_rect rects[most];
		int count = 0;
		bool whole = false; // everything, however big that is

		bool empty() const { return !whole && count == 0; }
		void clear() { count = 0; whole = false; }
		void add(t_rect rect, bool overlap = false); // when it's worth it, rectangles that are close to each other become one, so it can cover more than what was added. overlap: they may, for what can be done twice
		void add(const t_region& other, bool overlap = false);
		void clip(const t_rect& to);
		bool overlaps(const t_rect& rect) const;
		bool contains(const t_rect& rect) const; // all of it
		float pixels() const;   // of the rectangles
		t_rect bounds() const;  // around all of them
	};
	inline constexpr float nearly_all = 0.75f; // of a frame's pixels: when more than that changed it's drawn as a whole, looking for the rest isn't worth it

	enum e_found { nothing, times, something }; // times: the only difference is that an effect moved on by itself
	e_found find();                  // compares core::draw_data() with the frame before, what's different goes into undrawn
	inline t_region undrawn;         // since the last frame the window showed. ui::show() clears it
	void forget();                   // what the frame before looked like: everything is different then, also when this one was compared already
	void new_frame();                // effects::new_frame() calls it
	const t_region& to_draw();       // for the renderers: undrawn, or everything when the frame wasn't compared
	inline std::vector<t_region> lost; // for each of effects::commands: where the backdrop doesn't have what's behind it from an earlier frame anymore. drawing::plan() goes on with it
}
