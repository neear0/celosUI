#pragma once

#include <cstring>
#include <memory>
#include <tuple>
#include <type_traits>
#include <vector>

// everything a ui remembers from frame to frame, in one object: its size and scale, theme and sizes, input, surfaces, what
// the widgets keep and variables::config. shared by all of them are the window and the renderer (platform), fonts, images,
// shaders, themes::dark and light, style::limits and presets and the accessibility settings
//
//   ui::t_state preview; // a ui of its own, new
//   {
//       ui::within in(preview); // up to the end of the scope everything in celosia is about that one
//       ui::render(draw_preview);
//   }
//
// the globals are the ui being worked with, so using them costs nothing extra. within() changes places with what's in the object.
// for more windows see windows::open()

namespace celosia::ui {
	class t_state {
	public:
		t_state() = default;
		t_state(t_state&& other) = default;
		t_state& operator=(t_state&& other) = default;
		struct t_slot { virtual ~t_slot() = default; };
	protected:
		bool has_window = false; // it's another window of the same app, see windows.cpp
		bool own_look = false;   // which has a theme and sizes of its own
	private:
		friend class within;
		friend class meanwhile;
		void change_places();
		void enter();
		void leave();
		void enter_again(const t_state* until);
		bool inside = false;
		t_state* outer = nullptr; // the one it was entered from
		std::vector<std::unique_ptr<t_slot>> slots; // in the order of the parts, null until it's first used
	};

	class within { // between frames, not while one is built
	public:
		explicit within(t_state& state);
		~within();
		within(const within&) = delete;
		within& operator=(const within&) = delete;
	private:
		t_state& state;
	};

	// the same at any time, also in the middle of a frame: a window's events come when the system wants them to. null is the app's
	// first window. it can be told something then, but not built
	class meanwhile {
	public:
		explicit meanwhile(t_state* state);
		~meanwhile();
		meanwhile(const meanwhile&) = delete;
		meanwhile& operator=(const meanwhile&) = delete;
	private:
		static t_state* first();
		t_state* const state;
		t_state* const before;
		t_state* common; // the innermost one that both are in
	};

	enum e_whose { // is a value
		of_ui,     // every t_state has its own
		of_app,    // the windows of an app share it
		of_look,   // this too, but for one with a look of its own, see windows::t_options
		of_window, // only one with a window of its own has it, the rest draw into the one that's there
	};

	class t_part { // some of the globals a t_state has its own of
	public:
		explicit t_part(e_whose whose);
		virtual std::unique_ptr<t_state::t_slot> make() const = 0;
		virtual void swap(t_state::t_slot& slot) const = 0;
		const e_whose whose;
	};

	void swap_bytes(void* a, void* b, size_t size); // of something plain

	// which ones, once for each: static const ui::t_kept kept(one, another). a new ui has what they are here if they're plain
	// values, anything else starts empty
	template<class... T> class t_kept final : public t_part {
	public:
		t_kept(e_whose whose, T&... values) : t_part(whose), live(values...), first{ copy(values)... } {}
		explicit t_kept(T&... values) : t_kept(of_ui, values...) {}

		std::unique_ptr<t_state::t_slot> make() const override {
			auto slot = std::make_unique<t_values>();
			each([](auto&, auto& value, const auto& first) {
				if constexpr (std::is_trivially_copyable_v<std::remove_reference_t<decltype(value)>>)
					memcpy(&value, first.bytes, sizeof(value));
			}, *slot);
			return slot;
		}
		void swap(t_state::t_slot& slot) const override {
			each([](auto& live, auto& value, const auto&) {
				using t_value = std::remove_reference_t<decltype(value)>;
				if constexpr (std::is_trivially_copyable_v<t_value> && sizeof(t_value) > 64) // std::swap goes through an array one by one
					swap_bytes(&live, &value, sizeof(t_value));
				else {
					using std::swap;
					swap(live, value);
				}
			}, static_cast<t_values&>(slot));
		}
	private:
		template<class V> struct t_box { V value{}; };
		template<class V> struct t_bytes { alignas(V) unsigned char bytes[std::is_trivially_copyable_v<V> ? sizeof(V) : 1]; };
		struct t_values : t_state::t_slot { std::tuple<t_box<T>...> all; };

		template<class V> static t_bytes<V> copy(const V& value) {
			t_bytes<V> bytes{};
			if constexpr (std::is_trivially_copyable_v<V>)
				memcpy(bytes.bytes, &value, sizeof(V));
			return bytes;
		}
		template<class F> void each(const F& f, t_values& values) const {
			[&]<size_t... i>(std::index_sequence<i...>) { (f(std::get<i>(live), std::get<i>(values.all).value, std::get<i>(first)), ...); }(std::index_sequence_for<T...>());
		}

		std::tuple<T&...> live;
		std::tuple<t_bytes<T>...> first;
	};
}
