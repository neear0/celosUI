#pragma once

#include "changes.h"

// what the renderers do for a frame, step by step. plan() works it out from the draw lists: which draws show in the parts of the
// frame that have to be drawn again, and when what's behind glass is copied for it. the same for both of them, see drawing.cpp
namespace celosia::core::drawing {
	struct t_step { // a draw, or a callback when there's one
		const ImDrawCmd* callback;
		const t_drawlist* list;    // the callback's
		t_texture texture;
		int x, y, w, h;            // nothing outside of it is drawn, in framebuffer pixels
		unsigned int first, count; // its indices, counted over all lists
		unsigned int vertex;       // where its vertices begin, over all lists too
	};
	inline std::vector<t_step> steps;
	inline changes::t_region region;   // what the steps draw. whole: all of the frame, it's cleared before
	inline changes::t_region to_clear; // the parts of it to clear before, when it isn't whole. not where glass covers what was there

	struct t_copy { // of parts of the frame into the backdrop, before the effect that says so in its t_command::copy
		changes::t_region parts;
		int soften = -1;        // the blur that needs it blurred, by where it is in effects::commands. -1 when none does
		changes::t_region soft; // the parts to blur
	};
	inline std::vector<t_copy> copies;

	// changed: what has to be drawn at least. image: the size of what it's drawn into, in pixels, when that can be another one than
	// the frame's. stale: where it has an older frame than the last one while this one is drawn, besides what changed
	void plan(const ImDrawData* data, const changes::t_region& changed, const t_vec2& image = t_vec2(FLT_MAX, FLT_MAX), const changes::t_region& stale = {});

	struct t_sight { // of an effect, in framebuffer pixels
		t_rect area;   // what it draws
		t_rect needed; // where it looks, for what's behind it
		t_rect soft;   // what of that it needs blurred
		t_rect covers; // nothing under it shows there but through the glass
		float reach = 0.f; // how far a pixel of it looks, FLT_MAX when it can be anywhere in needed
		t_rect looks_at(const t_rect& part) const;  // where the pixels in that part of it look
		t_rect seen_from(const t_rect& part) const; // the pixels of it that look there
	};
	t_sight sight(const ImDrawData* data, const t_drawlist* list, int callback); // of the one that command of the list switches to

	struct t_pass { // the renderers run these after a copy with something to blur, in order
		int level;               // of the backdrop, it draws into that from the one before it
		bool soften;             // with soften.hlsl and the constants of the copy's soften, or with halve.hlsl
		changes::t_region parts; // of the level, in its pixels. they can overlap
	};
	int passes(const t_copy& copy, int width, int height, t_pass (&out)[4]); // for a backdrop that big, returns how many
}
