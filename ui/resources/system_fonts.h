#pragma once
#include <string_view>
#include <vector>

// characters none of the fonts compiled in has, from the ones the system has. windows reads and draws those itself
// (directwrite), nothing in here opens a font file. elsewhere there are none

namespace celosia::resources::system_fonts {
	struct t_drawn {
		std::vector<unsigned char> pixels; // rgba, not multiplied by the alpha. white unless it's in color
		int width = 0, height = 0;
		int left = 0, top = 0; // from where the character starts on the line's baseline, top is up
		float advance = 0.f;
		bool colored = false;
	};
	struct t_wanted {
		std::string_view text;  // utf-8, a character or what's put together from several
		float em = 16.f;        // its size in pixels
		bool bold = false, italic = false;
		bool color = false;     // when it has some
	};
	bool available();
	bool draw(const t_wanted& wanted, t_drawn* out); // false when no font has all of it
}
