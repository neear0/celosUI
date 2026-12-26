#pragma once
#include <string>
#include <string_view>

// keys that are pressed together, the way they're shown to the user: "Ctrl+S", "Ctrl+Shift+F5", "Alt+Left", "Ctrl++". a letter or a sign
// is the key that has it in the user's layout. input::shortcut() is for the app's window, platform::hotkey() also works while another program
// is in front, and widgets::shortcut() lets the user pick them
namespace celosia {
	struct t_shortcut {
		bool control = false, shift = false, alt = false;
		bool super = false;    // the windows key, also called that
		int key = 0;           // celosia::keys code, 0 for a sign: that isn't on the same key everywhere
		unsigned int sign = 0; // unicode, a small letter when it's one
		bool empty() const { return !key && !sign; }
		bool operator==(const t_shortcut&) const = default;
	};

	namespace input { struct t_typed; }

	namespace shortcuts {
		t_shortcut read(std::string_view text); // empty when it isn't one. however it's written: "ctrl + s", "Control+S", "Delete" and "Del"
		std::string written(const t_shortcut& keys);
		bool fits(const t_shortcut& keys, const input::t_typed& typed); // that was pressed
		int key_with(unsigned int sign, bool* shift); // celosia::keys code of the one it's on in the user's layout, and whether shift has to be held for it. 0 when there's none
		unsigned int sign_on(int key);                // without shift, 0 when it types nothing

		bool picking();            // widgets::shortcut() waits for some, so the app's own don't do anything meanwhile
		inline int picked_in = -2; // the last frame it did

		inline struct t_words { // what's written on the keys, for an app in another language. those above are always understood
			const char* control = "Ctrl", * shift = "Shift", * alt = "Alt";
#ifdef _WIN32
			const char* super = "Win";
#else
			const char* super = "Super";
#endif
			const char* enter = "Enter", * escape = "Esc", * space = "Space", * tab = "Tab", * backspace = "Backspace", * del = "Del", * insert = "Ins";
			const char* left = "Left", * right = "Right", * up = "Up", * down = "Down", * home = "Home", * end = "End", * page_up = "Page Up", * page_down = "Page Down";
			const char* menu = "Menu", * print = "Print", * pause = "Pause", * number = "Num"; // the last one goes before those of the number pad: "Num 5"
			const char* press = "Press the keys", * none = "None"; // in widgets::shortcut()
		} words;
	}
}
