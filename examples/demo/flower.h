#pragma once
#include "../../ui/ui.h"

// a celosia, grown from a number. it's thousands of hairs that are worked out in three dimensions in every frame, so it can
// turn, sway and lean away from the mouse
namespace demo {
	using namespace celosia;

	inline constexpr int seed_count = 1000000;

	struct t_traits { // what's known of a flower without growing it, for the table
		int seed;
		float hue, spread; // of its middle, and how far the tips are from that. both go around once from 0 to 1
		float height;      // in cm
		float heat;        // 0 to 1, how much it sparks
		int plumes;
		int name[2];
	};
	t_traits traits(int seed); // 1 to seed_count
	std::string name_of(const t_traits& traits);

	struct t_colors { t_color root, middle, tip; };
	t_colors colors_of(const t_color& middle, float spread);

	struct t_vec3 { float x, y, z; };

	struct t_pose {
		float turn = 0.f;      // around its stem, in radians
		float grown = 1.f;     // 0 to 1
		float wind = 1.f;
		float ruffle = 1.f;    // how curly
		float fullness = 1.f;  // 0 to 1, less is quicker to draw
		double time = 0.0;
		t_vec2 mouse = t_vec2(-FLT_MAX, -FLT_MAX); // it leans away from there
		t_vec2 push;           // and goes along with this, in heights of the flower
		t_color ground;        // what's behind it, the hairs at the back fade into that
	};

	class t_flower {
	public:
		void grow(int seed); // nothing happens when it's that one already
		int seed() const { return planted; }
		void draw(t_drawlist* drawlist, t_vec2 foot, float height, const t_colors& colors, const t_pose& pose);
		const std::vector<t_vec2>& tips() const { return tip_places; } // some of them, where they were drawn last

	private:
		struct t_twig { float at, length, side, lift, shade; };
		struct t_branch { int plume; float at, angle, length, lift, phase; int first, count; };
		struct t_plume { float foot, angle, lean, length, width, phase; };
		struct t_leaf { float at, angle, length, width, droop; };
		struct t_placed { int branch; float depth; };
		struct t_axis { t_vec3 from; float x, z, lean, length; };

		int planted = 0;
		float stem_bend = 0.f;
		std::vector<t_plume> plumes;
		std::vector<t_branch> branches;
		std::vector<t_twig> twigs;
		std::vector<t_leaf> leaves;
		std::vector<t_placed> placed;
		std::vector<t_axis> axes;
		std::vector<t_vec2> tip_places;
	};
}
