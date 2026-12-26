#pragma once
#include <initializer_list>
#include <type_traits>

// where widgets go, when one under the other isn't it. each cell is a function that adds what's in it, a cell can have a
// row or a column in it again:
//   layout::row({ layout::fit(), layout::grow(), layout::fixed(90.f) },
//       [&] { widgets::text("Name"); },
//       [&] { widgets::text_box("##name", &name); }, // widgets are as wide as their cell
//       [&] { widgets::button("Save"); });
// sizes are at scale 1. between cells is style::layout::gap, and style::layout::align says where in a row the lower ones go
namespace celosia::layout {
	struct t_size {
		float size = 0.f, grows = 0.f; // grows: its share of what the others leave
		float min = 0.f, max = FLT_MAX;
		bool fits = false;
	};
	constexpr t_size fixed(float size) { return { .size = size }; }
	constexpr t_size grow(float share = 1.f, float min = 0.f, float max = FLT_MAX) { return { .grows = share, .min = min, .max = max }; }
	constexpr t_size fit(float min = 0.f, float max = FLT_MAX) { return { .min = min, .max = max, .fits = true }; } // as big as what's in it

	struct t_cell { // a function with what it captured, which only has to be there during the call
		void* data;
		void (*call)(void* data);
		void operator()() const { call(data); }
	};
	template<class T> t_cell cell(T& fill) { return { (void*)std::addressof(fill), [](void* data) { (*(std::remove_reference_t<T>*)data)(); } }; }

	void share(const t_size* sizes, int count, float room, float* out); // how much of the room each gets, in pixels. out: those that don't grow have theirs in there already
	void row(const t_size* sizes, const t_cell* cells, int count);                  // side by side, over the width there is. 32 cells at most, like column()
	void column(const t_size* sizes, const t_cell* cells, int count, float height); // one under the other, 0 is the height that's left. for a header, what's between and a footer

	template<class... T> void row(std::initializer_list<t_size> sizes, T&&... fill) {
		const t_cell cells[] = { cell(fill)... };
		assert(sizes.size() == sizeof...(fill) && "a size for each cell");
		row(sizes.begin(), cells, smaller((int)sizes.size(), (int)sizeof...(fill)));
	}
	template<class... T> void column(std::initializer_list<t_size> sizes, T&&... fill) {
		const t_cell cells[] = { cell(fill)... };
		assert(sizes.size() == sizeof...(fill) && "a size for each cell");
		column(sizes.begin(), cells, smaller((int)sizes.size(), (int)sizeof...(fill)), 0.f);
	}

	// as many columns of the same width as fit without one getting narrower than min_width, filled row by row:
	//   layout::grid(140.f, (int)files.size(), [&](int i) { widgets::button(files[i].c_str()); });
	void grid(float min_width, int count, void (*fill)(void* data, int index), void* data);
	template<class T> requires std::is_invocable_v<T&, int>
	void grid(float min_width, int count, T&& fill) {
		grid(min_width, count, [](void* data, int index) { (*(std::remove_reference_t<T>*)data)(index); }, (void*)std::addressof(fill));
	}

	// one after the other in as many lines as it takes, each as wide as what's in it: tags, files, buttons that don't all fit next to
	// each other. between lines is the same gap as in them:
	//   layout::flow((int)tags.size(), [&](int i) { if (widgets::button(tags[i].c_str())) picked = i; });
	void flow(int count, void (*fill)(void* data, int index), void* data);
	template<class T> requires std::is_invocable_v<T&, int>
	void flow(int count, T&& fill) {
		flow(count, [](void* data, int index) { (*(std::remove_reference_t<T>*)data)(index); }, (void*)std::addressof(fill));
	}

	struct t_columns { // of a grid, in the room there is now
		int count;
		float width, gap;
		float left(int column) const { return rounded((width + gap) * column); }
		float right(int column) const { return rounded((width + gap) * column + width); }
	};
	t_columns columns(float min_width);

	// how big something would be, without drawing it: a card around text, a panel that has to know its height first. what's in it
	// can't be used meanwhile, so run the same function again to have it. width 0 is the width there is. not for groupboxes
	t_vec2 measure_cell(const t_cell& fill, float width);
	template<class T> requires std::is_invocable_v<T&>
	t_vec2 measure(T&& fill, float width = 0.f) { return measure_cell(cell(fill), width); }
}
