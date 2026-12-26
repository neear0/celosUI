#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../layout/layout.h"
#include "../shortcuts.h"

namespace celosia::menu { struct t_entry; }

// the app the way the system knows it: what it's called, its icon, the notifications it sends and what it has next to the clock
namespace celosia::platform {
	// "Celos", and which app that is: "com.example.celos", on linux its .desktop file is called that. set them before create(), or let
	// celosui_app() do that. without a name it's the title of the window, and that's also what tells it from other apps then
	inline std::string app_name, app_id;
	inline std::string app_version; // for the app itself, to say so somewhere
	inline bool own_dlls = false; // ui::run() only lets windows load its own ones, nobody can put another next to the program then. this allows those that come with the app

	// one at a time: when the app runs already, its window comes to the front and it gets what this one was started with. this one can end then.
	// call it first of all, once app_id says which app it is
	//   platform::app_id = "com.example.celos";
	//   if (platform::runs_already()) return 0;
	bool runs_already();
	// what the user started the app with: the files it should open, as whole paths, or an address that's meant for it. those of the first start,
	// and of later ones while it runs. once, so ask in every frame
	//   for (const std::string& path : platform::started_with()) open(path);
	std::vector<std::string> started_with();
	bool started_again(); // once, the user started it while it runs. for one that opens a new window then

	// a folder of the app's own, for what the user set, its files, how it was when it ended, or what it can make again. it's there once this
	// returns
	//   std::ofstream(path_of(platform::own_folder(platform::for_files) + "/notes.txt")) << notes;
	enum e_folder { for_settings, for_files, for_state, for_cache };
	std::string own_folder(e_folder what);
	inline std::string portable_folder; // all of it in there, for an app that's carried around on a stick. "data" is next to the program, wherever it was started

	struct t_icon { // a picture of any size, the system gets it as large as it wants it. 256 x 256 is enough for all of them
		std::vector<unsigned char> rgba; // 4 bytes per pixel, row after row
		int width = 0, height = 0;
		t_icon() = default;
		t_icon(const unsigned char* png, int png_size); // one that's compiled in, see resources::images. empty when it isn't a png
		t_icon(std::vector<unsigned char> rgba, int width, int height) : rgba(std::move(rgba)), width(width), height(height) {}
		t_icon sized(int size) const; // square and that large, or as large as it is when that's less
	};
	void set_icon(const t_icon& icon); // the app's, all its windows have it from now on. on windows it's the one in the .exe without it
	inline t_icon icon;
	inline std::span<const unsigned char> icon_png; // on linux it's this one without it, compiled in by celosui_app()

	struct t_notice {
		std::string title, text;
		std::vector<std::string> buttons; // two or three fit everywhere
		std::string picture;              // the path of a file with one, next to the text
		bool urgent = false;              // it stays until the user did something about it, also when they don't want to be disturbed
		bool silent = false;              // without a sound
		bool to_front = true;             // a click on it brings the app's window to the front. one on a button doesn't, see focus()
	};
	// a notification, for what the user should know while they look at something else. the system shows it, the way the user wants them.
	// it goes by a name of yours, another one by that name takes its place. from any thread
	//   platform::notify("build", { .title = "The build failed", .text = "3 tests are red", .buttons = { "Show them", "Try again" } });
	//   switch (platform::answered("build")) {
	//       case 0: show(); break;
	//       case 1: build(); break;
	//   }
	void notify(std::string_view name, const t_notice& notice);
	void take_back(std::string_view name); // it's not true anymore, or was read elsewhere
	inline constexpr int the_notice = 100;
	int answered(std::string_view name);   // once: the button that was clicked, or the_notice for the rest of it. -1 until then

	struct t_tray {
		const t_icon* icon = nullptr; // the app's without one. it has to stay where it is, another one shows when it's another t_icon
		const char* tip = nullptr;    // what the mouse resting on it says, the app's name without it
		bool keeps_running = false;   // the user closing the window only hides it while the icon shows, see hide()
	};
	// an icon next to the clock, for as long as it's called in every frame. true when it's clicked. with a menu for the right mouse button, which
	// the system shows. some desktops open it for the left one as well, so what a click does should be in there too:
	//   const bool clicked = platform::tray({ .tip = "42 messages", .keeps_running = true }, [&] {
	//       if (menu::item("Show")) platform::show();
	//       if (menu::item("Pause", nullptr, paused)) paused = !paused;
	//       menu::separator();
	//       if (menu::item("Quit")) platform::close();
	//   });
	//   if (clicked) platform::show();
	bool tray(const t_tray& options = {}, const layout::t_cell* menu = nullptr);
	template<class T> requires std::is_invocable_v<T&>
	bool tray(const t_tray& options, T&& menu) {
		const layout::t_cell in = layout::cell(menu);
		return tray(options, &in);
	}
	bool has_tray(); // the icon shows. some desktops have no place for any, a hidden window couldn't be brought back there

	struct t_hotkey {
		bool pressed = false; // once
		bool works = true;    // false when another program has these keys, or when the desktop gives none away
		operator bool() const { return pressed; }
	};
	// "Ctrl+Alt+K" (see shortcuts.h) was pressed, whatever program is in front. they're the app's for as long as that's asked for in every frame,
	// and nobody else hears of them. about: what they do. some desktops ask the user, or have a list of all programs' keys
	//   if (platform::hotkey("Ctrl+Alt+K", "Show the window")) platform::show();
	t_hotkey hotkey(std::string_view keys, const char* about = nullptr);

	// for the platform and tests
	inline bool takes_arguments = true; // of the program. testing::start() switches it off, the ones it was started with are for the test
	void start_again(const std::vector<std::string>& arguments); // while it runs, between two frames
	inline std::string opened_as; // the title that create() got
	std::string folder_for(e_folder what); // own_folder(), when it doesn't have to be there yet
	std::string name_of_app();
	std::string id_of_app();      // letters, digits, dots and lines. what its program is called when the app has none
	inline const char* notice_opens = "Open"; // some systems have what a click on it does written on a button, for apps in another language
	inline const char* no_window = "Its window can't be opened. The driver of the graphics card may be missing or too old."; // and what ui::run() says then
	struct t_shown { // a notification that was sent
		std::string name;
		t_notice notice;
		t_icon icon; // the app's, when the system doesn't know it
		std::atomic<int> answer = -1;
		std::atomic<bool> over = false; // it can't be answered anymore
	};
	void show_notice(const std::shared_ptr<t_shown>& shown); // in place of the one with that name
	void hide_notice(std::string_view name);
	void answer(t_shown& shown, int button);     // from any thread, these two as well
	void miss(const std::shared_ptr<t_shown>& shown); // there's nobody to show it. the app's window does then
	std::shared_ptr<t_shown> notice_of(std::string_view name); // null when there's none
	struct t_tray_look { // it stays as it is, another one takes its place
		t_icon icon;
		std::string tip;
		bool from_the_right = false; // the menu, see ui::right_to_left
		std::vector<menu::t_entry> entries;
	};
	void show_tray(const std::shared_ptr<const t_tray_look>& look); // null takes the icon away
	std::shared_ptr<const t_tray_look> tray_look();
	void tray_clicked(); // from any thread, these three
	void tray_picked(t_id entry);
	void tray_there(bool now); // whether there's something that takes it
	struct t_asked_keys {
		t_id id = 0;
		t_shortcut keys;
		std::string about;
	};
	void take_keys(const std::vector<t_asked_keys>& all, bool picking); // all that are asked for now, in place of the ones before. picking: the user picks some, so all of them go to the window for that long
	bool hotkey_pressed(t_id id);           // on the ui's thread, between two frames. false when nobody asked for it
	void hotkey_works(t_id id, bool works);
	t_id id_of_keys(const t_shortcut& keys);
}
