#pragma once
#include <functional>
#include <initializer_list>
#include <memory>
#include <new>
#include <span>

// a table. a column is its name and a function from a row to what it has there: a text, a number or a bool, or one that returns nothing
// and adds widgets. a member of the app's struct works as well
//   widgets::table("Files", files, {
//       { "Name", &t_file::name },
//       { "Size", [](const t_file& file) { return size_text(file.size); }, { .by = &t_file::size } }, // sorted by the number
//       { "Shared", [](t_file& file) { widgets::toggle("##shared", &file.shared); }, { .by = &t_file::shared } },
//   }, { .picked = &picked, .find = find });
// only the rows that show are asked for, so a million of them cost what 30 do. a click on a column's name sorts by it, once more turns that
// around and a third time puts the rows back. the user makes columns wider, drags them somewhere else and hides them with a right click.
// the arrows, page up and down, home and end go through the rows, enter opens one, ctrl+c copies the picked ones. a menu::context() after
// it is about the row that was clicked, which is picked then.
// rows can come, go and change from one frame to the next, but not while they're drawn: what a button in a row deletes goes after it
namespace celosia::widgets {
	struct t_table_text { // returned by a column whose texts aren't all alike
		std::string text;
		style::t_tone color = style::tones::text;
		const char* icon = nullptr; // a character in front of it
	};

	// what a row has in a column
	struct t_table_value {
		enum e_kind { nothing, text, number, flag }; // a number is a fraction or an integer
		e_kind kind = nothing;
		std::string_view shown;  // the text
		std::string own;         // where that is when the app's function made it
		double fraction = 0.0;
		int64_t integer = 0;     // of a natural number its bits
		enum e_number { whole, natural, single_precision, double_precision } type = whole;
		const char* icon = nullptr;
		bool colored = false;
		style::t_tone color;

		template<class T> void set(T&& value) {
			using t = std::remove_cvref_t<T>;
			icon = nullptr, colored = false;
			if constexpr (std::is_same_v<t, t_table_text>) {
				set(std::forward<T>(value).text);
				icon = value.icon;
				color = value.color;
				colored = true;
			}
			else if constexpr (std::is_same_v<t, std::string> && !std::is_lvalue_reference_v<T>) {
				own = std::forward<T>(value);
				shown = own;
				kind = text;
			}
			else if constexpr (std::is_same_v<t, char>) {
				own.assign(1, value);
				shown = own;
				kind = text;
			}
			else if constexpr (std::is_convertible_v<T, const char*>) {
				const char* const from = value;
				shown = from ? std::string_view(from) : std::string_view();
				kind = text;
			}
			else if constexpr (std::is_convertible_v<T, std::string_view>) {
				shown = value;
				kind = text;
			}
			else if constexpr (std::is_same_v<t, bool>) {
				integer = value;
				kind = flag;
			}
			else if constexpr (std::is_floating_point_v<t>) {
				fraction = (double)value;
				type = std::is_same_v<t, float> ? single_precision : double_precision;
				kind = value == value ? number : nothing;
			}
			else if constexpr (std::is_enum_v<t>)
				set((std::underlying_type_t<t>)value);
			else if constexpr (std::is_integral_v<t>) {
				integer = (int64_t)value;
				type = std::is_signed_v<t> || sizeof(t) < 8 ? whole : natural;
				kind = number;
			}
			else if constexpr (requires { value.has_value(); *value; }) { // std::optional, an empty one shows nothing and goes to the end
				if (value.has_value())
					set(*std::forward<T>(value));
				else
					kind = nothing;
			}
			else
				static_assert(sizeof(t) == 0, "a column shows texts, numbers and bools. return one of those, or nothing and add widgets");
		}
		template<class t> static constexpr e_kind kind_of() {
			if constexpr (std::is_void_v<t>)
				return nothing;
			else if constexpr (std::is_same_v<t, bool>)
				return flag;
			else if constexpr ((std::is_arithmetic_v<t> && !std::is_same_v<t, char>) || std::is_enum_v<t>)
				return number;
			else if constexpr (requires(t value) { value.has_value(); *value; })
				return kind_of<std::remove_cvref_t<decltype(*std::declval<t&>())>>();
			else
				return text;
		}
	};

	// a function from a row to that, or one that adds widgets
	struct t_table_get {
		void (*call)(void* f, void* row, t_table_value* out) = nullptr;
		t_table_value::e_kind kind = t_table_value::nothing; // nothing: it adds widgets
		alignas(8) unsigned char here[48] = {};
		std::shared_ptr<void> elsewhere; // when it's too large for there
		explicit operator bool() const { return call != nullptr; }
		void operator()(void* row, t_table_value* out) const { call(elsewhere ? elsewhere.get() : (void*)here, row, out); }
	};
	template<class Row> struct t_get : t_table_get {
		t_get() = default;
		template<class F> requires (!std::is_base_of_v<t_table_get, F>) t_get(F f) {
			static_assert(std::is_invocable_v<F&, Row&>, "a column needs a function that takes a row, or a member of it");
			if constexpr (std::is_invocable_v<F&, Row&>) {
				using t = std::invoke_result_t<F&, Row&>;
				kind = t_table_value::kind_of<std::remove_cvref_t<t>>();
				if constexpr (sizeof(F) <= sizeof(here) && alignof(F) <= 8 && std::is_trivially_copyable_v<F>)
					new ((void*)here) F(f);
				else
					elsewhere = std::make_shared<F>(std::move(f));
				call = [](void* f, void* row, t_table_value* out) {
					if constexpr (std::is_void_v<t>)
						std::invoke(*(F*)f, *(Row*)row);
					else
						out->set(std::invoke(*(F*)f, *(Row*)row));
				};
			}
		}
	};

	template<class Row> struct t_column_options {
		t_get<Row> by = {};          // what it's sorted by, when that's something else than what it shows
		layout::t_size width = {};   // layout::fixed(90.f), layout::grow(2.f) or layout::fit(). without it texts share the room that's left and numbers are as wide as they have to be
		float align = -1.f;          // 0 is left and 1 right, where numbers go by themselves
		int digits = -1;             // of a number behind the point, as many as it has without it
		const char* unit = "";       // after a number: " %"
		bool faint = false;          // not as important as the others
		bool hidden = false;         // until the user wants it to show
		bool sorts = true;           // a click on its name does
		bool key = false;            // each row has another one here, an id or a path. so what's picked stays picked when the app's rows go somewhere else, and only new ones are sorted in
	};
	struct t_table_column { // for every kind of row
		const char* name;
		t_table_get show, by;
		layout::t_size width;
		float align;
		int digits;
		const char* unit;
		bool faint, hidden, sorts, key;
	};
	template<class Row> struct t_column : t_table_column {
		template<class F> t_column(const char* name, F show, const t_column_options<Row>& with = {})
			: t_table_column{ name, t_get<Row>(std::move(show)), with.by, with.width, with.align, with.digits, with.unit, with.faint, with.hidden, with.sorts, with.key } {}
	};

	class t_picked_rows { // by their index in the app's rows
	public:
		bool has(int row) const { return row >= 0 && (size_t)row / 64 < bits.size() && (bits[row / 64] >> (row % 64) & 1) != 0; }
		void set(int row, bool on = true);
		void clear() { bits.clear(), many = 0; }
		int count() const { return many; }
		int last() const; // -1 without any
		std::vector<int> all() const; // from the first to the last
		bool operator==(const t_picked_rows& other) const;
	private:
		std::vector<uint64_t> bits;
		int many = 0;
	};
	struct t_table_picks {
		int* one = nullptr; // -1 is none
		t_picked_rows* many = nullptr;
		t_table_picks() = default;
		t_table_picks(int* row) : one(row) {}
		t_table_picks(t_picked_rows* rows) : many(rows) {}
	};
	struct t_table_order {
		int column = -1; // in the order the app has them. -1 is none
		bool down = false; // the largest first
	};

	struct t_table_options {
		t_table_picks picked = {};      // the address of an int for one row, or of a t_picked_rows for as many as the user likes, with ctrl, shift and ctrl+a
		std::string_view find = {};     // only the rows with all of its words in them, in any column. "muller" finds "Müller". from the text box with it the arrows and enter go through the rows as well
		std::string* columns = nullptr; // what the user made of the columns and what the rows are sorted by, for variables::keep(). without it that's forgotten when the app ends
		uint64_t version = 0;           // another one each time something in the rows changed, then all of them are looked at right away. without it that's noticed, but with many thousands of them only after a while
		t_table_order* order = nullptr; // when the app sorts the rows itself, like a database does: what the user wants them sorted by
		float height = 0.f;             // at scale 1, 0 is what's left of the room and below 0 that far from its end
		int max_rows = 0;               // instead of that: it's as tall as its rows, but no more than so many show
		float row_height = 0.f;         // at scale 1, 0 is for a line of text
		const char* empty = nullptr;    // what it says without any rows
		bool follow = false;            // scrolled to the end it stays there when rows are added, like a log
	};
	struct t_table_result {
		bool changed = false;  // the user picked something else, or what was picked is gone
		bool ordered = false;  // or another order, of options.order
		int opened = -1;       // a double click on this row, or enter
		int count = 0;         // so many show, not all with options.find
		operator bool() const { return changed; }
	};

	struct t_table_source { // the app's rows and columns
		int count;
		void* rows;
		void (*get)(void* rows, int row, const t_table_get& from, t_table_value* out);
		int column_count;
		const void* columns;
		const t_table_column& (*column)(const void* columns, int i);
	};
	t_table_result table(const char* label, const t_table_source& source, const t_table_options& options = {});

	// rows: whatever has a size() and a []. columns can also be in a std::vector<widgets::t_column<t_row>>, when only the running app knows them
	template<class Rows> concept t_table_rows = requires(Rows& rows) { std::size(rows); rows[0]; };
	template<class Rows> using t_row_of = std::remove_reference_t<decltype(std::declval<Rows&>()[0])>;
	template<t_table_rows Rows> t_table_result table(const char* label, Rows&& rows, std::span<const t_column<t_row_of<Rows>>> columns, const t_table_options& options = {}) {
		using t_rows = std::remove_reference_t<Rows>;
		using t_column = widgets::t_column<t_row_of<Rows>>;
		return table(label, { (int)std::size(rows), (void*)std::addressof(rows), [](void* rows, int row, const t_table_get& from, t_table_value* out) {
			auto&& one = (*(t_rows*)rows)[row];
			from((void*)std::addressof(one), out);
		}, (int)columns.size(), columns.data(), [](const void* columns, int i) -> const t_table_column& { return ((const t_column*)columns)[i]; } }, options);
	}
	template<t_table_rows Rows> t_table_result table(const char* label, Rows&& rows, std::initializer_list<t_column<std::type_identity_t<t_row_of<Rows>>>> columns, const t_table_options& options = {}) {
		return table(label, rows, std::span<const t_column<t_row_of<Rows>>>(columns.begin(), columns.size()), options);
	}
	// so many rows, a column's function takes the index of one
	inline t_table_result table(const char* label, int count, std::span<const t_column<const int>> columns, const t_table_options& options = {}) {
		return table(label, { count, nullptr, [](void*, int row, const t_table_get& from, t_table_value* out) { from(&row, out); },
			(int)columns.size(), columns.data(), [](const void* columns, int i) -> const t_table_column& { return ((const t_column<const int>*)columns)[i]; } }, options);
	}
	inline t_table_result table(const char* label, int count, std::initializer_list<t_column<const int>> columns, const t_table_options& options = {}) {
		return table(label, count, std::span<const t_column<const int>>(columns.begin(), columns.size()), options);
	}

	inline float table_reads = 0.003f; // seconds in a frame that it takes at most to read the rows it sorts or searches, when that's many. another thread does the rest
	inline struct t_table_words { // for apps in another language
		const char* reset = "Reset the columns";
		const char* none = "Nothing found";
		const char* column = "Column %d"; // one without a name
	} table_words;
}
