#pragma once

#include "changes.h"

// what the last frames took and what they were for, see tools::open(). nothing of it is counted until something asks for it
namespace celosia::core::costs {
	struct t_frame {
		double at = 0.0;           // when it was, in seconds
		float build = 0.f;         // ms, like the others: the app's own code and the widgets
		float compare = 0.f;       // finding what looks different than before
		float draw = 0.f;          // giving that to the graphics card, and waiting for it when it's behind
		float gpu = 0.f;           // what the card took for one of the last ones, it's only known a few frames later
		bool drawn = false;        // the others looked like the one before
		bool changed = false;      // something in it did, not only a shader that moves. another one comes right after it then
		int draws = 0, switches = 0;   // draw calls, and shaders that were switched to
		int pixels = 0, copied = 0;    // that were drawn, and copied for what looks through them
		changes::t_region parts;   // of the window that looked different, in framebuffer pixels
		int left_out = 0;          // so many before it aren't here, see describe()

		struct t_cause {           // why there's another one after it without anything coming in
			const char* what = nullptr; // a shader's name or the like, null when it's something at this item
			t_id item = 0;
			float in = 0.f;        // so many seconds later, 0 is right away
		};
		static constexpr int most_causes = 6;
		t_cause causes[most_causes];
		int cause_count = 0;
	};
	inline constexpr int most = 300;    // so many are kept
	inline bool counting = false;       // every window has its own
	void count(bool on);                // from its next frame on
	const std::vector<t_frame>& frames(); // in order, up to twice as many as most

	// what items are called is only known in a frame that's described (accessibility.h). the next two are after this, which takes longer,
	// so they aren't among the frames. accessibility::tree() has the names then, and different the items in it that don't look the same in both
	void describe();
	inline int describing = 0;          // so many to go
	inline std::vector<t_id> different;

	// ui:: and what eases call these
	void begin();
	void built();
	void compared(bool changed, bool draws);
	void drawn();
	void add_cause(float in);
	inline const char* because = nullptr; // what add_cause() takes, otherwise it's the last item core::add() got
	void item(t_id node); // accessibility::item() does, while there's something to describe
}
