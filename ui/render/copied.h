#pragma once

// what was drawn into a surface from some point on, kept by itself. it can be drawn again somewhere else, also once what drew it is
// gone: what's dragged goes along with the mouse like that, see widgets::drags(). shaders are copied too, but for ones that show
// what's under them
namespace celosia::render {
	constexpr t_rgba faded(t_rgba color, float alpha) { return (color & 0x00FFFFFF) | (t_rgba)((float)(color >> 24) * saturate(alpha) + 0.5f) << 24; }

	class t_copy {
	public:
		bool take(const core::t_last& widget); // the one that was just drawn, with the scroll areas in it. false when that's nothing, it stays what it was then
		void draw(t_drawlist* drawlist, t_vec2 pos, float alpha = 1.f) const; // with its top left there
		void clear();
		bool empty() const { return parts.empty(); }
		t_vec2 size() const { return place.size(); }
		t_vec2 begins() const { return place.min; } // where in the widget. a text in a row that's wider is only as wide as it is
		float ground() const { return covered; } // how much shows through what it's on: 1 for a button's or a card's color that nothing does, less for a see-through one. 0 when there's none, a text by itself
	private:
		struct t_taking;
		void add(t_taking& now, const core::t_surface* surface, int vertex, int index, bool within);
		struct t_part { // a draw
			t_rect clip;
			t_texture texture = nullptr;
			uint64_t version = 0; // of the texture. it may be gone by the time this is drawn, or another one
			int effect = -1;
			int vertices = 0, indices = 0;
		};
		struct t_effect {
			effects::t_command command;
			uint64_t versions[effects::max_textures] = {};
		};
		// everything is from the widget's top left on
		std::vector<t_part> parts;
		std::vector<t_vertex> vertices;
		std::vector<t_index> indices;
		std::vector<t_effect> effects;
		std::vector<float> constants; // theirs
		std::vector<effects::t_batched> batch;
		t_rect place;
		int letters = 0; // which atlas they're from
		float covered = 0.f;
	};
}
