#pragma once
#include <atomic>
#include <functional>
#include <memory>

// things that take a while to make and don't need the frame that's being built, like a picture's pixels or a shader. other threads
// make them while the app goes on, in the order they came, and whoever needs one waits for it, or makes it when no thread has begun.
// so an app can have as many as it likes without starting later: a frame only waits for the ones it shows

namespace celosia {
	namespace loading {
		struct t_job {
			enum { waiting, begun, done };
			std::function<void()> work;
			void (*then)() = nullptr;
			std::atomic<int> state = waiting;
		};
		void start(const std::shared_ptr<t_job>& job, bool first = false);
		void finish(t_job& job);
		void stop(t_job& job);
		void end(); // no thread begins with another one, waits for the ones that are at it. platform::destroy_textures() calls it
	}

	template<class T> class t_loading { // what make() returns
	public:
		// then() is called once it's there, by the thread that made it: ui::wake for something that shows. first: it's quick, the others wait for it
		explicit t_loading(std::function<T()> make, void (*then)() = nullptr, bool first = false) {
			result->work = [to = result.get(), make = std::move(make)] { to->value = make(); };
			result->then = then;
			loading::start(result, first);
		}
		t_loading(t_loading&&) = default;
		~t_loading() { if (result) stop(); }
		bool ready() const { return result->state == loading::t_job::done; }
		T& get() { if (!ready()) loading::finish(*result); return result->value; }
		void stop() { loading::stop(*result); } // it isn't needed anymore. get() gives an empty one then, unless a thread has begun
	private:
		struct t_result : loading::t_job { T value = {}; };
		std::shared_ptr<t_result> result = std::make_shared<t_result>();
	};
}
