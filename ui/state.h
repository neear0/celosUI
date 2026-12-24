#pragma once

#include <cstring>
#include <memory>
#include <mutex>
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
// the globals are the ui being worked with, so using them costs nothing extra. within() changes places with what's in the object

namespace celosia::ui {
	class t_state {
	public:
		t_state() = default;
		t_state(t_state&& other) = default;
		t_state& operator=(t_state&& other) = default;
		struct t_slot { virtual ~t_slot() = default; };
	private:
		friend class within;
		void change_places();
		bool inside = false;
		std::vector<std::unique_ptr<t_slot>> slots; // by t_part::index, null until it's first used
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

	class t_part { // some of the globals a t_state has its own of
	public:
		t_part();
		virtual std::unique_ptr<t_state::t_slot> make() const = 0;
		virtual void swap(t_state::t_slot& slot) const = 0;
	};

	// which ones, once for each: static const ui::t_kept kept(one, another). a new ui has what they are here if they're plain
	// values, anything else starts empty
	template<class... T> class t_kept final : public t_part {
	public:
		explicit t_kept(T&... values) : live(values...), first{ copy(values)... } {}
		t_kept(std::mutex& mutex, T&... values) : t_kept(values...) { this->mutex = &mutex; } // for what other threads use as well

		std::unique_ptr<t_state::t_slot> make() const override {
			auto slot = std::make_unique<t_values>();
			each([](auto&, auto& value, const auto& first) {
				if constexpr (std::is_trivially_copyable_v<std::remove_reference_t<decltype(value)>>)
					memcpy(&value, first.bytes, sizeof(value));
			}, *slot);
			return slot;
		}
		void swap(t_state::t_slot& slot) const override {
			std::unique_lock<std::mutex> lock;
			if (mutex)
				lock = std::unique_lock(*mutex);
			each([](auto& live, auto& value, const auto&) {
				using std::swap;
				swap(live, value);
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
		std::mutex* mutex = nullptr;
	};
}
