#pragma once
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

// anything can be taken somewhere else with the mouse. drags() is about the widget before it: once that's held and moved, what it stands
// for goes along. takes() is about the widget before it as well, and has what was let go on it, once. what goes where is told by its type,
// so what isn't the same thing gets a type of its own
//   widgets::button(song.name.c_str());
//   widgets::drags(t_song_id{ song.id });
//   ...
//   widgets::button("Favorites");
//   if (const auto dropped = widgets::takes<t_song_id>())
//       favorites.push_back(dropped->id);
// escape or a right click ends it, and an area scrolls while it's held near its edge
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
	template<class T> const T* dragged() { return (const T*)drag::what(&drag::kind_of<T>); } // what's on its way, null when it's nothing of the kind. for who only takes some of them: a folder doesn't go into itself
}
