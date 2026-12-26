#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>

#include "as_text.h"

// what the user set is there again the next time the app starts
namespace celosia::variables {
	// say it once for each of them, after platform::app_id, which says whose they are. it gets what it was the last time, and is saved by itself
	// about a second after it changed. what it is before is what it is until the user sets it, and it has to stay where it is
	//   static float volume = 0.5f;
	//   variables::keep("volume", &volume);
	// for bools, numbers, enums, texts, t_vec2, colors, and lists of them (std::vector and std::array)
	template<class T> void keep(std::string_view name, T* value);
	// anything else that has a ==, as a text of yours without line breaks. read says false when it can't, the value stays what it was then
	//   variables::keep("curve", &curve, [](const t_curve& curve) { return curve.text(); }, [](std::string_view text, t_curve* curve) { return curve->read(text); });
	template<class T> void keep(std::string_view name, T* value, std::type_identity_t<std::function<std::string(const T& value)>> write, std::type_identity_t<std::function<bool(std::string_view text, T* value)>> read);
	void keep_config(); // everything in variables::config, after what you put there yourself. so nothing secret should be in there

	void reset(std::string_view name = ""); // to what it was before keep(), all of them without a name
	void forget(std::string_view name);     // the value goes away before the app ends. what it was is still saved
	void save();                            // what changed, right away. platform::destroy() does it too
	std::string settings_file();            // where that is, see platform::own_folder()

	// for keep()
	class t_saved {
	public:
		explicit t_saved(void* at) : at(at) {}
		virtual ~t_saved() = default;
		virtual bool changed() = 0;       // since it was asked the last time
		virtual bool is_first() const = 0; // it's what it was before keep()
		virtual std::string text() const = 0;
		virtual bool read(std::string_view text) = 0;
		virtual void reset() = 0;
		void* const at;
	};
	bool is_kept(std::string_view name, const void* value);
	void keep(std::string_view name, std::unique_ptr<t_saved> value);
	template<class T> bool same(const T& a, const T& b) {
		if constexpr (std::is_floating_point_v<T>)
			return a == b || (a != a && b != b); // one that isn't a number is never the same as itself
		else if constexpr (std::is_same_v<T, t_color>)
			return a.value == b.value;
		else
			return a == b;
	}

	template<class T> class t_saved_value final : public t_saved {
	public:
		using t_write = std::function<std::string(const T& value)>;
		using t_read = std::function<bool(std::string_view text, T* value)>;
		t_saved_value(T* value, t_write write, t_read read) : t_saved(value), value(*value), first(*value), last(*value), as_text(std::move(write)), from_text(std::move(read)) {}
		bool changed() override {
			if (same(value, last))
				return false;
			last = value;
			return true;
		}
		bool is_first() const override { return same(value, first); }
		std::string text() const override { return as_text(value); }
		bool read(std::string_view text) override {
			T now = value;
			if (!from_text(text, &now))
				return false;
			last = value = std::move(now);
			return true;
		}
		void reset() override { value = first; }
	private:
		T& value;
		const T first;
		T last;
		const t_write as_text;
		const t_read from_text;
	};

	template<class T> void keep(std::string_view name, T* value, std::type_identity_t<std::function<std::string(const T& value)>> write, std::type_identity_t<std::function<bool(std::string_view text, T* value)>> read) {
		if (!is_kept(name, value))
			keep(name, std::make_unique<t_saved_value<T>>(value, std::move(write), std::move(read)));
	}
	template<class T> void keep(std::string_view name, T* value) {
		if (!is_kept(name, value))
			keep(name, std::make_unique<t_saved_value<T>>(value, as_text::of<T>, as_text::is<T>));
	}
}
