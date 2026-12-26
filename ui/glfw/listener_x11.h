#pragma once
#include <atomic>
#include <functional>
#include <thread>

struct _XDisplay;
union _XEvent;

namespace celosia_glfw::x11 {
	// a connection of the app's own to the x server, with a thread that waits for what comes in there. for things that have nothing to do with
	// the app's windows, or that can't wait for the ui
	class t_listener {
	public:
		// it's called on the thread, and gone before the connection is. with null at first and after everything that came in, after poke(), and when
		// the time is over that it says then: how many milliseconds it waits at most, -1 for as long as it takes
		using t_hears = std::function<int(_XDisplay* display, _XEvent* event)>;
		explicit t_listener(t_hears hears);
		~t_listener(); // it isn't called anymore from then on
		t_listener(const t_listener&) = delete;
		void poke(); // from any thread
	private:
		void run(_XDisplay* display, t_hears hears);
		int wakes[2] = { -1, -1 };
		std::atomic<bool> ends = false;
		std::thread thread;
	};

	void forgive(_XDisplay* display, bool now); // a connection like that: what it does to a window that's gone doesn't end the app. until it's closed
	int forgiven(_XDisplay* display); // how many mistakes it has made by now
}
