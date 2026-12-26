#pragma once
#include "demo.h"
#include "flower.h"

// what all pages share: the flower that's planted, and what flies around in the window
namespace demo {
	struct t_ember { t_vec2 pos, speed; float age, life, size, warm; };

	struct t_garden {
		t_flower flower;
		int seed = 1;
		float grown = 1.f;       // 0 to 1
		bool burning = false;    // it goes down to its roots and comes up again
		float turn = 0.4f, turning = 0.f; // around its stem, and how fast it still does after it was let go of
		float wind = 1.f, ruffle = 0.6f, fullness = 1.f, spin = 0.15f, heat = 0.7f;
		t_vec4 color;            // where the accent is on its way to, see-through when it's there
		std::vector<t_ember> embers;
		float to_come = 0.f;     // parts of the next one
		uint32_t dice = 1;
		float light = 1.f;       // of the window's background
		t_vec2 light_place = t_vec2(0.5f, 0.6f); // 0 to 1
		float flash = 0.f;       // from the fireworks, it fades by itself
		double time = 0.0, last_time = -1.0;
		float step = 0.f;
		t_vec2 wave_from;
		float wave_age = 1.f, wave_strength = 1.f;
	};
	inline t_garden garden;

	t_colors colors();             // of the flower, they follow the accent
	void plant(int seed, t_vec2 from); // the window takes its colors, and a wave runs through it from there
	void plant_any(t_vec2 from);
	void burn();                   // the one that's there, a phoenix does the rest
	void ember(t_vec2 from, t_vec2 speed, float size, float life);
	void burst(t_vec2 from, int count, float speed);
	void grow();                   // a step on, every frame
	void draw_embers(t_drawlist* drawlist);
	float roll();                  // 0 to 1
	inline float roll(float from, float to) { return from + (to - from) * roll(); }
}
