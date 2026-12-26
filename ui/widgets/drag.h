#pragma once
#include <concepts>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// anything can be taken somewhere else with the mouse. drags() is about the widget before it: once that's held and moved, what it stands
// for goes along. takes() is about the widget before it as well, and has what was let go on it, once. what goes where is told by its type,
// so what isn't the same thing gets a type of its own
//   widgets::button(song.name.c_str());
//   widgets::drags(t_song_id{ song.id });
//   ...
//   widgets::button("Favorites");
//   if (const auto dropped = widgets::takes<t_song_id>())
//       favorites.push_back(dropped->id);
// escape or a right click ends it, and an area scrolls while it's held near its edge. rows that only change places do all of it by
// themselves, see widgets::list() further down
namespace celosia::widgets::drag { // what the two are made of
	using t_kind = const void*;
	template<class T> inline char kind_of = 0; // its address is the type's. not a constant, linkers put those that are the same in one place

	template<class T> t_id id_of(const T& what) { // tells widgets apart that have no id, when what they stand for can. 0 when it can't
		if constexpr (std::is_convertible_v<const T&, std::string_view>)
			return hash_bytes(std::string_view(what).data(), std::string_view(what).size(), 1);
		else if constexpr (std::has_unique_object_representations_v<T> && std::is_trivially_copyable_v<T>)
			return hash_bytes(&what, sizeof(T), 1);
		else
			return 0;
	}
	bool starts(t_kind kind, t_id value); // the widget before it goes along with the mouse from now on, what it stands for is asked for
	void begin(std::shared_ptr<const void> what, const char* label);
	bool begin_picture();        // that widget is on its way, and what's added up to end_picture() shows next to the mouse. as wide as the widget
	void end_picture();
	bool on_its_way(bool shows); // the same, it's faint now. shows: it's what's next to the mouse, unless there's a label
	const void* what(t_kind kind); // is on its way anywhere, null when it's nothing of that kind
	t_id from();                   // which drags() it's from, 0 when nothing is

	inline void (*begins)() = nullptr; // the first one sets these, core calls them where a frame begins and ends. an app without any doesn't have them
	inline void (*ends)() = nullptr;
}

namespace celosia::widgets {
	// true while it's on its way, the widget is faint then. next to the mouse is the widget itself, or a label
	template<class T> bool drags(const T& what, const char* label = nullptr) {
		if (drag::starts(&drag::kind_of<T>, drag::id_of(what)))
			drag::begin(std::make_shared<T>(what), label);
		return drag::on_its_way(true);
	}
	template<class T, class F> requires std::is_invocable_v<F&> // or widgets of the app: "3 songs"
	bool drags(const T& what, F&& picture) {
		if (drag::starts(&drag::kind_of<T>, drag::id_of(what)))
			drag::begin(std::make_shared<T>(what), nullptr);
		if (drag::begin_picture()) {
			picture();
			drag::end_picture();
		}
		return drag::on_its_way(false);
	}
	inline bool drags(const char* text, const char* label = nullptr) { return drags(std::string(text), label); }

	enum e_takes {
		takes_on_it,   // the widget
		takes_between, // over or under it, a line shows where: rows. when it takes something on it as well that's its middle
		takes_beside,  // to the left or the right of it: tabs, pictures
		takes_inside,  // anywhere in what's being filled: a scroll_area, a popup, the window. what's in there comes first
	};
	template<class T> struct t_taken : std::optional<T> {
		bool after = false; // under it, or where a line goes on. otherwise over it, or where a line comes from
		bool copy = false;  // ctrl was held
	};
	struct t_landed { bool here = false, after = false, copy = false; };
	t_landed lands(drag::t_kind kind, e_takes where, const char* text); // whether it was let go here just now
	// text: what it says there while something is over it, it has an outline then as soon as that's on its way
	template<class T> t_taken<T> takes(e_takes where = takes_on_it, const char* text = nullptr) {
		t_taken<T> out;
		if (const t_landed landed = lands(&drag::kind_of<T>, where, text); landed.here) {
			out.emplace(*(const T*)drag::what(&drag::kind_of<T>));
			out.after = landed.after;
			out.copy = landed.copy;
		}
		return out;
	}
	// a list whose rows the user puts in another order: each one can be dragged by whatever in it has no use for that, alt+up and
	// alt+down move the one the keyboard is in. true when they changed
	//   if (widgets::list("Songs", &songs, [](t_song& song) { widgets::text(song.name.c_str()); }))
	//       save();
	// with .shares they go from one list to another that has it too, and that takes what widgets::drags() has of the same type as well. each
	// takes() of that type gets a copy, a row stays where it is then. when the app changes the rows while one is on its way it's looked for
	// again if two can be compared with ==, otherwise it's let go of once there are more or less of them
	struct t_rows { // what list() does with them
		void* data;
		void (*fill)(void* data, int index);
		int (*size)(void* data);
		void (*move)(void* data, int from, int to); // the one at from is at to then
		void (*insert)(void* data, int at, const void* what);
		void (*erase)(void* data, int at);
		std::shared_ptr<const void> (*copy)(void* data, int index);
		bool (*same)(void* data, int index, const void* what); // null when two can't be compared
		drag::t_kind kind;
	};
	bool list(const char* label, const t_rows& rows, const t_list_options& options);
	template<class T> struct t_never_copied {}; // the kind of those that can't be, nothing else takes it
	template<class T, class F> requires std::is_invocable_v<F&, T&> || std::is_invocable_v<F&, T&, int>
	bool list(const char* label, std::vector<T>* rows, F&& row, const t_list_options& options = {}) {
		struct t_both { std::vector<T>* rows; std::remove_reference_t<F>* row; } both{ rows, std::addressof(row) };
		constexpr bool copies = std::is_copy_constructible_v<T>;
		t_rows all{ .data = &both, .kind = copies ? &drag::kind_of<T> : &drag::kind_of<t_never_copied<T>> };
		all.fill = [](void* data, int i) {
			const t_both& both = *(t_both*)data;
			if (i >= (int)both.rows->size()) // one took itself out
				return;
			if constexpr (std::is_invocable_v<F&, T&, int>)
				(*both.row)((*both.rows)[i], i);
			else
				(*both.row)((*both.rows)[i]);
		};
		all.size = [](void* data) { return (int)((t_both*)data)->rows->size(); };
		all.move = [](void* data, int from, int to) {
			std::vector<T>& rows = *((t_both*)data)->rows;
			T one = std::move(rows[from]);
			for (const int step = from < to ? 1 : -1; from != to; from += step)
				rows[from] = std::move(rows[from + step]);
			rows[to] = std::move(one);
		};
		all.insert = [](void* data, int at, const void* what) {
			if constexpr (copies)
				((t_both*)data)->rows->insert(((t_both*)data)->rows->begin() + at, *(const T*)what);
		};
		all.erase = [](void* data, int at) { ((t_both*)data)->rows->erase(((t_both*)data)->rows->begin() + at); };
		all.copy = [](void* data, int i) -> std::shared_ptr<const void> {
			if constexpr (copies)
				return std::make_shared<T>((*((t_both*)data)->rows)[i]);
			else
				return std::make_shared<char>();
		};
		if constexpr (copies && std::equality_comparable<T>)
			all.same = [](void* data, int i, const void* what) { return (*((t_both*)data)->rows)[i] == *(const T*)what; };
		return list(label, all, options);
	}

	template<class T> const T* dragged() { return (const T*)drag::what(&drag::kind_of<T>); } // what's on its way, null when it's nothing of the kind. for who only takes some of them: a folder doesn't go into itself
}
