#pragma once
#include <functional>
#include <initializer_list>
#include <optional>
#include <source_location>

#include "../ui.h"

// testing an app's own ui, without a window or a display. it's used the way a person would, by what's written on things:
//
//   #include <ui/testing/testing.h>
//   using namespace celosia;
//
//   int main() {
//       if (!testing::start())
//           return 1;                        // there's no graphics driver
//       testing::t_app app(my_window);       // what the app gives ui::render()
//       app.fill("Name", "Ada");
//       app.click("Save");
//       testing::check(app.has("Saved"), "saving says so");
//       app.same_as("tests/saved.png");      // and looks like it did the last time
//       return testing::finish();
//   }
//
// what can't be done, a click on something that isn't there for example, is broken like a check that fails, and says why.
// time only goes on frame by frame, 60 to the second, and nothing is eased or moves by itself, so tests are fast and come out
// the same every time. accessibility::reduced_motion = accessibility::off after start() tests with animations
namespace celosia::testing {
	using at = std::source_location; // leave it out, it's for saying where in the test it was

	bool start(t_vec2 size = { 800.f, 600.f }); // initialize::context(), a device that draws off-screen and the default fonts
	int finish(); // says how many were broken and closes all of it. what main() returns: 0 when none were
	bool check(bool ok, const char* what, at where = at::current());
	int broken();
	inline void (*on_broken)(const char* what, const at& where) = nullptr; // instead of printing and counting it, for a test framework

	struct t_what { // "Save", or { "Save", accessibility::e_role::button } when there's more than one kind of it
		std::string_view name; // as it's read out loud: the label, the text before it without one, or what accessibility::name() says
		std::optional<accessibility::e_role> role;

		t_what(const char* name) : name(name) {}
		t_what(const std::string& name) : name(name) {}
		t_what(std::string_view name, accessibility::e_role role) : name(name), role(role) {}
	};

	struct t_things { // of another program: files, or one that isn't on the computer
		std::vector<std::string> paths;
		std::vector<unsigned char> contents;
		std::string name = "picture.png"; // of that one
	};

	class t_app { // a ui of its own (ui::t_state), so one test doesn't change what the next one starts with
	public:
		explicit t_app(void (*window)());

		// another window it opened, or is going to, with windows::open(). used like the first one: app.window("Settings").click("Wifi")
		t_app& window(std::string_view title);
		bool is_open(std::string_view title);
		void resize(t_vec2 size); // the window, for how it looks in a small one. it starts out like start() says

		// each of these goes on until nothing moves anymore, for 3 seconds at most. false when it couldn't be done
		bool click(const t_what& what, at where = at::current());
		bool double_click(const t_what& what, at where = at::current());
		bool right_click(const t_what& what, at where = at::current());
		bool hover(const t_what& what, at where = at::current());
		bool drag(const t_what& what, t_vec2 by, at where = at::current());
		bool drag(const t_what& what, const t_what& onto, t_vec2 there = { 0.5f, 0.5f }, at where = at::current()); // there: how far from its left and its top, { 0.5f, 0.9f } is under a row
		bool wheel(const t_what& what, float notches, at where = at::current()); // over it, positive is up
		bool fingers(const t_what& what, float notches, float speed = 0.f, at where = at::current()); // the same on a touchpad, lifted while they go that many notches a second
		bool fill(const t_what& what, std::string_view text, at where = at::current()); // clicks a text box or number and types it in place of what's there
		bool set(const t_what& what, double number, at where = at::current()); // a slider or number
		bool show(const t_what& what, at where = at::current()); // scrolls it into view, the ones above do that too
		bool click(t_vec2 pos, int button = 0, int times = 1, at where = at::current());
		bool type(std::string_view text, at where = at::current());
		bool press(int key, std::initializer_list<int> held = {}, at where = at::current()); // press('S', { keys::control })
		bool press(std::string_view keys, at where = at::current());  // "Ctrl+S"
		bool hotkey(std::string_view keys, at where = at::current()); // the same while another program is in front, see platform::hotkey()
		bool pick(std::string_view name, const std::vector<std::string>& paths, at where = at::current()); // what the user picks in the window that dialog::open_file(name) and the others open, which there is none of here. nothing is closing it
		// what the user drags here from another program, see widgets::takes_files(). false when it isn't taken there, which isn't broken
		bool drag_over(const t_what& what, const t_things& things, at where = at::current()); // it stays there until it's dropped or somewhere else
		bool drop(const t_what& what, const t_things& things, at where = at::current());
		bool paste(const t_things& things, at where = at::current()); // copied elsewhere, and pasted where the keyboard is
		const platform::t_notice* notice(std::string_view name); // what platform::notify() has the system show. null when there's none, or it was answered
		bool click_notice(std::string_view name, int button = platform::the_notice, at where = at::current()); // the user clicks one of its buttons, or somewhere else on it
		void start_again(const std::vector<std::string>& arguments = {}); // the user starts the app while it runs, see platform::started_with()
		std::string settings(); // what variables::keep() saved, the way it is in the file. there's none here
		void settings(std::string_view before); // what's in it when the app starts, before it calls keep()
		const platform::t_tray_look* tray(); // the icon next to the clock, null without one. good until the next frame
		bool click_tray(at where = at::current());
		bool pick_in_tray(std::string_view label, at where = at::current()); // in its menu, or a sub menu
		bool close(); // the user closes the window. false when it stays open or is only hidden, see platform::stay_open() and tray()
		void wait(double seconds);
		void frames(int count = 1);
		bool settle(); // false when it still moves after 3 seconds

		// what's there. rows of a widgets::list() that don't show aren't
		const accessibility::t_node* find(const t_what& what); // null when there's none. good until the next frame
		bool has(const t_what& what) { return find(what) != nullptr; }
		bool on(const t_what& what, at where = at::current());          // checked, switched on, picked or open
		bool disabled(const t_what& what, at where = at::current());
		std::string value(const t_what& what, at where = at::current()); // the text in a text box, a slider's "40 dB", what a combo has picked
		std::string everything(); // all of it, indented by what it's in. to look at, or to keep and compare

		std::vector<unsigned char> picture(); // like platform::capture()
		bool save(const std::string& png);
		// compares it with a picture from before. when it's another one, it's saved next to it as "name.new.png" to look at, and
		// take over by renaming it. when there's none it's saved and has to be looked at, which is broken as well.
		// drivers don't draw exactly the same: a pixel is off when one of its channels is by more than tolerance, of 255
		bool same_as(const std::string& png, int tolerance = 8, int pixels_off = 0, at where = at::current());

		template<class F> void use(const F& f) { // for style::set_scale(), variables::config and the like, which are this ui's own
			if (const t_in in(*this); in)
				f();
		}
	private:
		struct t_in { // its ui is the one that's worked with, but not when it's another window that isn't open
			explicit t_in(t_app& of);
			explicit operator bool() const { return open; }
			ui::within app;
			std::optional<ui::within> window;
			bool open;
		};
		struct t_picture { std::vector<unsigned char> pixels; int width = 0, height = 0; };

		t_app(t_app& of, std::string_view title) : of(&of), title(title) {}
		t_app& first() { return of ? *of : *this; }
		bool there(const std::string& action, const at& where);
		void to_front();
		const accessibility::t_node* look(const t_what& what, const char* action, const at& where);
		const accessibility::t_node* get(const t_what& what, const char* action, const at& where);
		bool mouse(const t_what& what, int button, int times, const char* action, const at& where);
		bool step(bool show = false);
		void hold(); // the left button where the mouse is, let_go() lets go of it
		void take_to(t_vec2 pos);
		void let_go();
		t_picture take();

		void (*draw)() = nullptr;
		ui::t_state state;
		t_vec2 size;             // of the app's first window, all apps draw into the same one
		std::vector<std::unique_ptr<t_app>> others; // window()
		t_app* front = this;     // the one that was used last
		t_app* of = nullptr;     // the app, when this is one of its other windows
		std::string title;
	};
}
