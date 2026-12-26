#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// the app the way the system knows it: what it's called, its icon and the notifications it sends
namespace celosia::platform {
	// "Celos", and which app that is: "com.example.celos", on linux its .desktop file is called that. set them before create(). without a
	// name it's the title of the window, and that's also what tells it from other apps then
	inline std::string app_name, app_id;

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

	// for the platform and tests
	inline std::string opened_as; // the title that create() got
	std::string name_of_app();
	std::string id_of_app();      // letters, digits, dots and lines, "celosia-ui" when the app has none
	inline const char* notice_opens = "Open"; // some systems have what a click on it does written on a button, for apps in another language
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
}
