#pragma once
#include <numeric>

// what widgets::list() remembers of one. ordered.cpp puts its rows in another order
namespace celosia::lists {
	struct t_heights { // of the rows, a binary indexed tree: changing one, summing up to one and finding the one at a height take log n steps
		struct t_node { // of the rows a power of two before it, up to it
			double sum = 0.0;
			int known = 0;
		};
		std::vector<float> rows; // below 0: not known yet
		std::vector<t_node> tree;
		float estimate = 0.f;    // for a row that isn't known

		int count() const { return (int)rows.size(); }
		t_node up_to(int row) const; // all before it
		double top(int row) const;
		int at(double y) const;      // the row there, count() past the last one
		void set(int row, float height);
		void resize(int count);      // cutting some off leaves the others' nodes as they are, new ones at the end start out unknown
		void enlarge(float factor);
		void forget();
		void moved(); // rows were put somewhere else
	};

	struct t_built { int index, from, to; }; // its items are the ones from this core::item_count() up to that
	struct t_list {
		t_heights heights;
		float width = 0.f, scale = 0.f, font_size = 0.f; // what the heights are for
		double total = 0.0;     // of all rows
		double end = -1.0;      // where the surface was sent to stay at its end, -1 when it wasn't
		double above = 0.0;     // what's in the surface before it
		int averaged = 0;       // how many rows the estimate is the average of
		int columns = 0;        // how many there are in a row
		std::vector<t_built> built; // in its last frame

		// what the ids in a row come from. where it is, up to the first time that one gets another place: from then on they keep theirs, so what
		// a row has open and where the keyboard is go along with it
		std::vector<int> numbers;
		int next_number = 0;
		void count(int rows); // so many there are now
		int number(int index) const { return numbers.empty() ? index : numbers[index]; }
		int where(int number) const { // it is now, -1 when it's nowhere
			if (numbers.empty())
				return number;
			for (size_t i = 0; i < numbers.size(); i++)
				if (numbers[i] == number)
					return (int)i;
			return -1;
		}
	};

	struct t_order { // rows that can be put in another order, see ordered.cpp
		virtual int begin(t_list& list, t_id id) = 0; // how many there are
		virtual void add(int index, const core::t_last& row, int items, const layout::t_columns& columns) = 0; // it was built. items: core::item_count() before it
		virtual bool end(const t_rect& under) = 0; // true when they changed. under: what's left of the surface under the last one
	protected:
		~t_order() = default;
	};
	bool build(const char* label, int count, void (*fill)(void* data, int index), void* data, const widgets::t_list_options& options, t_order* order);
}
