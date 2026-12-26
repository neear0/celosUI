#pragma once
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <iostream>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <climits>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <map>
#include <vector>

#include "basics.h"
#include "render/draw_list.h"
#include "resources/typeface.h"
#include "resources/pictures.h"

#include "state.h"
#include "effects/effects.h"
#include "style/style.h"
#include "core/core.h"
#include "core/drawing.h"
#include "core/costs.h"
#include "render/render.h"
#include "debug/debug.h"
#include "accessibility/accessibility.h"
#include "layout/layout.h"
#include "shortcuts.h"
#include "widgets/widgets.h"
#include "widgets/table.h"
#include "system/app.h"
#include "system/files.h"
#include "system/settings.h"
#include "tools/tools.h"
#include "old_names.h"

namespace celosia {
	// values by their names. looking one up with text that isn't a std::string, a literal or a widget's label, doesn't make one
	struct t_name_hash {
		using is_transparent = void;
		size_t operator()(std::string_view name) const { return std::hash<std::string_view>()(name); }
	};
	template<class T> struct t_by_name : std::unordered_map<std::string, T, t_name_hash, std::equal_to<>> {
		T& operator[](std::string_view name) { // makes one when there's none
			const auto it = this->find(name);
			return it != this->end() ? it->second : this->try_emplace(std::string(name)).first->second;
		}
		friend void swap(t_by_name& a, t_by_name& b) noexcept { a.swap(b); } // the map's own, std::swap makes a third one
	};

	namespace initialize {
		void context(); // everything in style and the themes as it is at the start. there's no need to call it
		void destroy(); // what it made, last of all
		void fonts(); // the fonts the ui is drawn with: "default", "default_smaller", "title", "bold", "italic", "bold_italic" and "mono", and the ones for characters those don't have
	}

	namespace resources {
		// characters are drawn into one texture the first time something shows them, so a font costs nothing until it's used
		// and text can have any character that one of the fonts has
		namespace fonts {
			enum e_hinting : unsigned int { // how characters are fitted to the pixels
				hinting_light, // to whole pixels up and down only, close to their real shape
				hinting_full,  // the way the font asks for
				hinting_none,
			};
			struct t_font {
				const unsigned char* data; // ttf or otf, compiled in, see font_data. it's read as long as the font is there
				int data_size;
				float size;                // the height of a line in pixels at scale 1, it follows style::scale
				e_hinting hinting = hinting_light;
				bool bold = false;         // thickens a font that has no bold of its own
				bool italic = false;       // slants one that has no italic
				bool pixelated = false;    // no smooth edges, for pixel fonts
			};

			t_typeface* add(const std::string& name, const t_font& font); // at any time. one by the same name is replaced, everything drawn with it changes. null when it isn't a font
			t_typeface* get(std::string_view name); // when there's none by that name the one that's called "default", or the first one added
			t_typeface* get(std::string_view name, float size); // the same font at another size (at scale 1)
			bool has(std::string_view name);
			std::vector<std::string_view> names(); // of all that were added
			t_typeface* styled(const t_typeface* font, float size, bool bold, bool italic); // thickened or slanted, for one that comes without a bold or an italic
			inline int version = 0; // another number once text can be wider or narrower than before: a font or a fallback was added
			float size_of(const t_typeface* font);     // at scale 1, what it was added with or asked for
			float line_height(const t_typeface* font); // in pixels
			float baseline(const t_typeface* font);    // from a line's top to where the characters stand. two fonts on one line are lined up by it

			// where characters a font doesn't have come from, the first one added is looked in first. it's drawn as big as the
			// text around it, times scale. false when it isn't a font
			bool add_fallback(const unsigned char* data, int data_size, float scale = 1.f, e_hinting hinting = hinting_light);

			// on windows, what none of those have comes from the system's fonts

			// emoji are in the text's color. this has them in color from a font that has some (layers of them, COLR version 0),
			// or without one from windows. families, flags and skin tones are put together then. false when there's no such font
			bool use_emoji(const unsigned char* data = nullptr, int data_size = 0, float scale = 1.f);
			// one line of text as pixels, for something of the app's own that takes its shape: how much of each it covers, 0 to 255, row after row
			struct t_mask { std::vector<unsigned char> covered; int width = 0, height = 0; };
			t_mask mask(std::string_view text, const t_typeface* font);
			int next(const char* text, const char* end, unsigned int* c); // the character text starts with, for t_typeface::character(), and how many bytes it is. an emoji put together from several is one, with a number after unicode's last

			// for ui::begin() and the platform:
			void new_frame(); // follows style::scale, and makes the texture bigger when it's full
			void upload();    // what was drawn into the texture since the last time
			void release();   // the texture, platform::destroy() calls it
			void restore();   // it's blank, all of it has to be uploaded again
		}

		namespace images {
			struct t_image {
				t_texture texture = nullptr;
				t_vec2 size;   // in pixels
			};

			bool add(const std::string& name, const unsigned char* png, int png_size); // false when it isn't a png. it's decoded on another thread, a frame that shows it waits for that. before platform::create() it's done while the window is made
			const t_image& get(std::string_view name); // one with a null texture when there's none by that name
			void clear();  // frees every texture, platform::destroy() calls it
			std::vector<unsigned char> decode(const unsigned char* png, int png_size, int* width, int* height); // 4 bytes per pixel (rgba), row after row. empty when it isn't one
			std::vector<unsigned char> png(const std::vector<unsigned char>& rgba, int width, int height); // the other way around, platform::capture() for example
			bool save(const std::string& path, const std::vector<unsigned char>& rgba, int width, int height); // that in a file
			inline t_by_name<t_image> map;
		}

		namespace font_data { // compiled into the binary, see resources/embed_resources.cmake. an app that doesn't call initialize::fonts() only has the ones it uses
			extern const unsigned char* const poppins_regular;
			extern const int poppins_regular_size;
			extern const unsigned char* const poppins_italic;
			extern const int poppins_italic_size;
			extern const unsigned char* const poppins_bold;
			extern const int poppins_bold_size;
			extern const unsigned char* const jetbrains_mono;
			extern const int jetbrains_mono_size;
			// parts of the noto fonts
			extern const unsigned char* const noto_sans;    // more latin, greek, cyrillic, punctuation
			extern const int noto_sans_size;
			extern const unsigned char* const noto_math;    // arrows and math
			extern const int noto_math_size;
			extern const unsigned char* const noto_symbols; // check marks, stars, shapes
			extern const int noto_symbols_size;
			extern const unsigned char* const noto_emoji;   // in one color, the text's
			extern const int noto_emoji_size;
		}
	}

	namespace variables {
		struct t_title {
			std::string name = "celos"; // in the text color
			std::string accent = "UI";  // right after it, in the accent
		};
		inline t_title title; // shown in the titlebar. changed later on, the window's name in the taskbar follows
		
		namespace config {
			inline t_by_name<int> ints;
			inline t_by_name<float> floats;
			inline t_by_name<bool> bools;
			inline t_by_name<t_vec2> vec2;
			inline t_by_name<std::string> strings;
		}

		namespace temporary {
			inline t_by_name<int> ints;
			inline t_by_name<float> floats;
			inline t_by_name<bool> bools;
			inline t_by_name<t_vec2> vec2;
			inline t_by_name<std::string> strings;
		}
	}

	namespace animations {
		struct t_value {
			t_vec4 value;            // floats use x and t_vec2 uses x, y
			double last_used = 0.0;  // ui::time when it was last set
		};
		inline std::unordered_map<t_id, t_value> values; // one entry per animated value
		inline double forget_after = 10.0; // seconds a value can go unused before it's dropped, it starts at its goal again when it's back
		inline float base_speed = 2.f;
		inline float delta_time = 0.f; // the frame time animations step by, ui::delta_time evened out, see new_frame()

		enum e_method{ smooth, linear };

		void new_frame(); // updates delta_time, ui::begin() calls it every frame

		namespace functions {
			float calc_linear(float current_value, const float goal_value, float speed);
			float calc_smooth(float current_value, const float goal_value, float speed);

			void tab_switch();
		}

		// items key their animations by their id (core::id()), so items with the same label in different surfaces don't share one:
		// key("button_glow", id). things that exist once can use a name: key("groupbox_active_spacing")
		t_id key(std::string_view name, t_id seed = 0);
		float get(t_id id);              // 0 when there's nothing by that key
		void snap(t_id id, float value); // sets it at once, without easing

		// eases the value towards goal_value a step and returns it, a new value starts at goal_value
		float set(t_id id, const float goal_value, float speed = 0, e_method method = e_method::smooth);
		t_vec2 set(t_id id, const t_vec2 goal_value, float speed = 0, e_method method = e_method::smooth);
		t_vec4 set(t_id id, const t_vec4 goal_value, float speed = 0, e_method method = e_method::smooth);
	}

	namespace ui {
		inline t_vec2 size = { 800, 600 }; // the window's, it follows when this is changed and this follows when the user resizes it
		inline bool active = true;

		inline double time = 0.0;          // seconds since the first frame, begin() moves it on
		inline float delta_time = 0.f;     // seconds the last frame took
		inline float fixed_step = 0.f;     // every frame takes this long whatever the clock says, for tests. 0 follows the clock
		inline t_vec2 display_size;        // the window's drawable area, 0 while it's minimized. begin() asks the platform
		inline t_vec2 framebuffer_scale = { 1.f, 1.f }; // framebuffer pixels per unit of ui::size

		enum e_cursor { cursor_arrow, cursor_text, cursor_resize_x, cursor_resize_y, cursor_resize_down, cursor_resize_up, cursor_hand, cursor_count }; // down and up are diagonal, falling and rising to the right
		inline e_cursor cursor = cursor_arrow; // the mouse's this frame, an arrow unless something under it asks for another

		inline bool right_to_left = false; // the ui is laid out from the right, for arabic and hebrew, all of it from the next frame on. see core::mirrored()

		inline std::string tab_active;  // last tab button pressed
		inline std::string tab_current; // tab being drawn, follows tab_active once the switch animation hides the old one

		void begin();
		void end();                    // finishes the frame and shows it, when it's different from the last
		void build(void (*window)());  // a frame without showing it, core::draw_data() has it
		void render(void (*window)()); // a whole frame: window draws the app's window between begin() and end()
		int run(const char* title, void (*window)()); // a whole app: its window, as large as ui::size, until that's closed. for main() to return, 1 when there's no window to show. what's set before it is there from the first frame on

		// idling, see idle.cpp. a frame that looks like the one on screen isn't drawn, and once nothing moves poll() waits for an
		// event before the next. moving shaders pause while the window isn't focused, so it gets there with those too
		inline float idle_interval = 0.1f; // seconds a wait takes at most, the ui is then built once to see if the app changed something. FLT_MAX only builds it for events and wake()
		void wake();    // ends the wait, from any thread: there's something new to show
		void call(std::function<void()> f); // from any thread: f runs on the ui's before the next frame, so it can change what that shows
		void animate(); // call it in a frame when something is moving that doesn't show yet, the next frame comes right away
		void animate_in(float seconds); // the same for something that only changes in a while (the text box's blinking cursor), the window can idle until then
		void redraw();  // the next frame is drawn even when it's the same
		bool idle();    // nothing moved for a few frames

		// for begin(), end(), poll() and the platform
		void show(bool draw = true);     // draw false only looks whether it changed
		void follow_title();             // tells the system when variables::title changed, show() does it every frame
		void after_frames(void (*f)());  // f is called after every frame that was built, by parts of celosui that an app may not have
		inline thread_local bool its_thread = false; // this is the one that frames are built on
		float wait_time();               // how long it may wait for an event, 0 for not at all
		float due_in(float frame_time, bool came); // seconds until the next frame should be built, came: something came in for the window. one that wasn't drawn takes as long as the display's
		float step_after(float seconds); // the frame time without the wait
		inline float shared_step = 1.f;  // how much of this frame's time no other window of the app has had yet, for what they share: a theme easing in
	}

	namespace functions {
		t_vec2 mouse_vec2();
	}

	namespace inputsystem {
		namespace registry { // indexed by virtual key code
			inline std::array<bool, 256> watched{};  // keys refresh() keeps track of
			inline std::array<bool, 256> state{};    // held state of watched keys this frame
			inline std::array<bool, 256> previous{}; // and last frame
		}

		namespace key {
			bool down(int key); // went down since last frame, the same answer for every caller during a frame
			bool up(int key);   // went up since last frame
			bool held(int key); // down right now, asks the platform every time

			void watch(int key);   // down() and up() watch keys on their first call, which reports nothing for that frame. watch a key beforehand to avoid that
			void unwatch(int key);
		}

		void refresh();		// this has to be ran every frame
	}

	// the window's own mouse and keyboard, from the platform's events for the window: the mouse while it's over the window
	// or a button is held on it, the keys while the window has the focus. inputsystem asks about keys anywhere, at any time
	namespace input {
		enum e_button { left, right, middle, button_count };

		// the platform's side, as the events come in
		void add_mouse_pos(t_vec2 pos);   // in the window, -FLT_MAX once the mouse left it
		void add_mouse_button(int button, bool down);
		void add_wheel(float notches, float to_side = 0.f); // positive is away from the user, scrolling up, and to the left
		void add_fingers(float notches, float to_side = 0.f); // the same on a touchpad, small parts of a notch: what's scrolled goes along with the fingers, a wheel's steps are eased
		void add_fingers_up(float notches, float to_side = 0.f); // they were lifted while they moved that many notches a second. it goes on by itself then and gets slower
		void add_wheel_or_fingers(float notches, float to_side = 0.f, float of_fingers = 0.65f); // where nobody says which it was. a wheel turns by whole notches, a fine one by an 8th, a 10th or a 12th. of_fingers: how many of ours one of a touchpad's is, windows means about 100 pixels with it
		void add_key(int key, bool down); // celosia::keys code, a key held down comes again as it repeats
		void add_char(unsigned int character); // typed, a unicode code point. with the keyboard's layout and dead keys worked out already
		void add_composition(const std::string& text, int cursor, int marked_from = 0, int marked_to = 0); // what an input method is putting together (utf-8, the cursor in bytes), it isn't typed until it arrives by add_char(). empty when there's nothing. marked is the part of a sentence that something is picked for
		void add_focus(bool focused);     // losing it lets go of the keys and buttons, without them counting as released
		bool settled();                   // it's known where the next key goes. not after tab, enter, escape or a click, until the ui showed where that led

		// applies the events since the last frame, ui::begin() calls it. a button that went down and up between two frames
		// is down for this one and up for the next, a quick click isn't lost
		void new_frame();
		void settle(bool stayed); // at a frame's end, whether the keyboard is where it was after the one before

		// the ui's side, the same answers for the whole frame
		t_vec2 mouse_pos();              // where it is for what's being drawn, from the right in a ui that's laid out from there
		t_vec2 mouse_in_window();        // and in the window, whichever way that is
		bool mouse_down(int button);
		bool mouse_clicked(int button);  // went down this frame
		bool mouse_released(int button); // went up this frame
		int mouse_clicks(int button);    // on the frame it went down: 1 for a click, 2 for a double click, 3 for a triple one and so on. 0 otherwise
		float wheel();                   // notches this frame, a touchpad's are small parts of one
		float wheel_to_side();           // the same sideways, positive is to where a line begins: a touchpad's, a mouse's that tilts, or any while shift is held
		bool wheel_is_exact();           // both are a touchpad's, what they move goes there right away instead of easing
		bool wheel_goes_on();            // by itself, the fingers pushed it and were lifted
		void stop_wheel();               // there's nowhere further for it to go
		bool pending();                  // events are left for the next frame, or it still has to show where one led
		bool used();                     // a button, a key or the wheel, or the mouse moved while a button is held. what an app shows elsewhere may have changed by it
		bool key_down(int key);
		bool key_pressed(int key, bool repeat = true); // went down this frame, or repeated unless repeat is false
		bool focused();

		// what was typed this frame, keys and characters in the order they came, for something that edits text
		struct t_typed {
			int key;                // celosia::keys code, 0 for a character
			unsigned int character; // unicode code point, 0 for a key
			bool control, shift, alt, super = false; // held while it was pressed
		};
		const std::vector<t_typed>& typed();
		bool take(int key);              // takes one press of it out of typed() and key_pressed(), unless shift, ctrl or alt was held. false when there's none
		// "Ctrl+S" was pressed, see shortcuts.h, so it's taken out and nothing else hears of it. repeat: also while it's held. what a text box needs
		// while something is typed there is left to it, like ctrl+z or a letter, and enter, space and the arrows to what the keyboard is on.
		// nothing under a dialog or a menu hears of any
		//   if (input::shortcut("Ctrl+S")) save();
		bool shortcut(std::string_view keys, bool repeat = false);
		const std::string& composition(); // see add_composition()
		int composition_cursor();
		void composition_marked(int* from, int* to); // the same when there's none
		void end_composition();           // it's dropped, the platform's input method starts over
		inline bool (*paste_first)(t_id text_box) = nullptr; // see widgets::takes_files(). true when what's in the clipboard went there, so it isn't text for the box

		// for tools::open(): while it's on, the mouse points at what's in the window instead of using it. nothing there sees it but the wheel
		struct t_pointing {
			bool on = false;
			t_vec2 pos;           // in the window
			bool clicked = false; // the left button went up
			bool ended = false;   // the right one did, or escape was pressed
		};
		inline t_pointing pointing; // every window has its own
	}

	namespace keys { // key codes used by inputsystem, these match the windows virtual key codes and other platforms translate them
		enum : int {
			mouse_left = 0x01, mouse_right = 0x02, mouse_middle = 0x04,
			backspace = 0x08, tab = 0x09, enter = 0x0D, shift = 0x10, control = 0x11, alt = 0x12, escape = 0x1B, space = 0x20,
			left = 0x25, up = 0x26, right = 0x27, down = 0x28, insert = 0x2D, del = 0x2E, home = 0x24, end = 0x23, page_up = 0x21, page_down = 0x22,
			menu = 0x5D, // the one that opens what a right click does
			print = 0x2C, pause = 0x13,
			super = 0x5B, // the windows key, the right one is the next number
			pad_0 = 0x60, // the number pad, + n for its other digits. behind them are * + - . and /
			// '0'-'9' and 'A'-'Z' are their ascii values
			f1 = 0x70, // f1 + n for f(n + 1), up to f24
			// the others are windows' too: those for signs aren't the same in each layout, see shortcuts::key_with()
		};
	}

	namespace platform { // one implementation per backend: win32/ (Win32 + D3D11) and glfw/ (GLFW + Vulkan). it's about the window that's being drawn
		inline constexpr t_vec2 in_the_middle = { FLT_MAX, FLT_MAX }; // of the screen the mouse is on, so where the user started the app
		bool create(const char* title, t_vec2 pos, t_vec2 size); // window, device and renderer. size is at scale 1, it becomes ui::size times style::scale (the window and the layout), see style::set_scale(). it's on the screen from its first frame on
		bool create_offscreen(t_vec2 size); // the same without a window, for tests and benchmarks: frames are drawn into an image that capture() reads. there's no input but what's added to celosia::input
		bool resize_offscreen(t_vec2 size); // the one that's drawn, false when that's not possible
		bool poll();         // handles the windows' events and waits for them, see windows.cpp. false once the window has been closed
		void new_frame();
		void wake();         // ends poll()'s wait, from any thread
		void present();      // renders core::draw_data() and shows it
		t_vec2 display_size();      // the window's drawable area in units of ui::size, 0 while it's minimized
		t_vec2 framebuffer_scale(); // framebuffer pixels per unit
		void destroy();

		std::vector<unsigned char> capture(); // the last frame presented off-screen, 4 bytes per pixel (rgba, multiplied by the alpha), row after row. empty with a window
		inline bool measure_gpu = false; // fills in frame_stats.gpu_ms, costs a little
		struct t_frame_stats {
			int drawn_pixels = 0;  // of the last frame that was drawn, the rest looked like before
			int copied_pixels = 0; // by effects that read what's under them
			float gpu_ms = 0.f;    // how long the gpu took for the last frame it's known of, a few back
		};
		inline t_frame_stats frame_stats;
		inline std::string gpu_name; // the graphics card frames are drawn by, once there's a device

		bool key_held(int key);  // celosia::keys code, works while the window isn't focused where the platform allows it
		int key_with(unsigned int sign, bool* shift); // see shortcuts, for the user's keyboard
		unsigned int sign_on(int key);
		t_vec2 cursor_pos();     // screen coordinates
		t_rect window_rect();    // screen coordinates
		t_vec2 screen_size();
		struct t_screen {
			t_rect all, work;  // work is without the taskbar
			bool snaps = true; // windows' own snapping is switched on
		};
		t_screen screen_at(t_vec2 pos); // the monitor there, or the nearest one
		t_vec2 size_before_snap();      // while the system has it snapped to a part of the screen (win+arrow), otherwise 0
		void move(t_vec2 pos);
		void resize(t_vec2 size);          // changing ui::size does the same. not while it's maximized or full screen
		void set_window_rect(t_rect rect); // both at once
		// the system takes the window: it moves it along with the mouse, or pulls its edges (e_edge added up), until the button is let go of. from is
		// where on the screen it was pressed. called every frame until the button is up, which it is for the ui once the system has the window. false
		// when it leaves that to window::drag(), like windows, which would stop the app meanwhile
		enum e_edge { edge_left = 1, edge_right = 2, edge_top = 4, edge_bottom = 8 };
		bool drag(int edges, t_vec2 from);

		// set these before create()
		inline bool resizable = false;             // from its edges, and by a double click on the titlebar. see style::window::resize_edge
		inline bool snapping = true;               // a resizable one dropped at the screen's edge fills that half, a quarter in a corner and all of it at the top, and a preview shows it before
		inline t_vec2 min_size = { 320.f, 200.f }; // the user can't make it smaller, at scale 1
		inline t_rect maximize_button;             // where the window has one this frame, windows 11 shows its layouts when the mouse is on it. render::titlebar() sets it, for one of your own do it every frame

		enum e_window_state { window_normal, window_maximized, window_fullscreen };
		e_window_state window_state();
		void maximize();   // the screen without the taskbar
		void fullscreen(); // all of the screen the window is on
		void restore();    // from full screen to what it was before, from maximized to its own size
		void minimize();   // while it is display_size() is 0
		void focus();      // in front of the others and with the keyboard, when the system lets it
		void hide();       // it isn't on the screen anymore nor in the taskbar, and neither are the windows that stay above it. the app goes on, see tray()
		void show();       // it is again, and in front. focus() does that too
		bool hidden();
		void close();      // poll() returns false
		void ask_to_close(); // close(), unless stay_open() has something to say or it's only hidden, see tray(). the titlebar's button does this, and the user in the taskbar
		// call it in every frame with whether something would be lost. true when the user wants to close the window, which stays open then:
		//   if (platform::stay_open(unsaved)) dialog::open("Close without saving?");
		//   if (dialog::confirm("Close without saving?", "What you wrote is lost then.", "Close")) platform::close();
		bool stay_open(bool stays);

		// a rectangle on the screen, under the window and over all others, that the mouse goes through: where the window goes when it's
		// let go, see window::drag() and t_look::t_snap. the next call replaces it, opacity 0 takes it away. on linux it's only the border without a compositor
		struct t_preview {
			t_rect rect;
			t_rgba fill = 0, border = 0;
			float border_size = 0.f, rounding = 0.f; // in pixels
			float opacity = 0.f;
			bool same_picture(const t_preview& other) const { // it's only faded
				return rect.min == other.rect.min && rect.max == other.rect.max && fill == other.fill && border == other.border && border_size == other.border_size && rounding == other.rounding;
			}
		};
		void show_preview(const t_preview& preview); // every frame while there's one
		std::vector<uint32_t> preview_corners(const t_preview& preview, int* corner); // for the platform to draw it with: its corners and a pixel between them, 2 * corner + 1 wide and high, 0xAARRGGBB multiplied by the alpha

		void* native_window(); // the HWND, or x11's Window. null off-screen
		// windows only: every message the app's windows get, before celosui handles it. for hotkeys, the tray and the like. true when
		// it's handled, result is what windows gets back then. windows::is_first() says whether it's for the window from create()
		inline std::function<bool(unsigned int message, uintptr_t w_param, intptr_t l_param, intptr_t& result)> on_message;

		// input is read right after the last frame showed, so what it does is on screen a frame later. off, up to three frames are
		// on their way at once, which only helps a graphics card that can't keep up with the display. set it before create()
		inline bool low_latency = true;
		inline bool topmost = true; // the window stays above others, set it before create()
		void bring_to_top();        // above other topmost windows that opened since. on windows that happens by itself when another window comes to the front
		void attention();           // the window's button in the taskbar stands out until the user looks at it

		std::string clipboard(); // the text in it, utf-8
		void set_clipboard(const std::string& text);
		// linux has another one, for what was selected last in any program: the middle button types it. text boxes and markdown() take care
		// of both by themselves. on windows it's always empty
		std::string selected();
		void set_selected(const std::string& text);
		bool open_link(std::string_view address);   // in the user's browser or mail program. only http, https and mailto, others could start anything: false. off-screen it only says so in opened_link
		// a file with the program the user has for it, or a folder. a program, a script or a shortcut is started by it, so only what the app wrote or
		// the user picked, never a path out of a text from somebody else. false when there's nothing at that path
		bool open_path(std::string_view path);
		bool show_in_folder(std::string_view path); // the file manager with that file in it, for one that was just saved. nothing is started by it
		inline std::string opened_link, opened_path, shown_path; // the last ones, off-screen that's all that happens
		void pick_files(const std::shared_ptr<dialog::t_pick>& pick); // dialog::open_file() and the others, it's answered later on
		void set_cursor(ui::e_cursor cursor);       // the mouse's over the window, ui::cursor
		void set_text_input(const t_rect* cursor);  // where text is being typed, in the window, for the input method's window. null when nothing takes text, the input method is off then
		void end_composition();                     // the input method drops what it's putting together

		bool blur_supported(); // the os can blur what's behind the window (windows, kwin on x11), known once create() ran, see style::window::background
		void set_blur(bool enabled); // of all the app's windows

		struct t_preferences { // what the user set up in the system, see accessibility::follow_system
			bool reduced_motion = false;
			bool high_contrast = false;
			bool middle_pastes = true; // the middle button types what's selected, gnome can turn that off
			t_color background, text, accent; // for high contrast, when text isn't see-through. windows has them
		};
		const t_preferences& preferences();
		void describe(const accessibility::t_tree& before, const accessibility::t_tree& now); // tells screen readers what changed, after each frame that was described
		void announce(const char* text, bool now);

		// textures for images, after create(). rgba is 4 bytes per pixel, row after row
		// a copy is kept to make it again when the graphics device is lost. without keep it's blank then until update_texture(), see on_device_restored
		t_texture create_texture(const unsigned char* rgba, int width, int height, bool keep = true); // null when it couldn't be made
		// for pixels that take a while: make() returns them on another thread, so it should only use what it brings along. a frame that
		// shows the texture waits for it. instead of a copy being kept it's called again, what update_texture() changed is gone then. works before create() too
		t_texture create_texture(int width, int height, std::function<std::vector<unsigned char>()> make);
		// changes a part of it, the next frame that shows the texture is drawn even when the rest is the same. rgba is the whole image, image_width wide. shows: false when nothing shows that part yet. returns false when it couldn't be done
		bool update_texture(t_texture texture, const unsigned char* rgba, int image_width, int x, int y, int width, int height, bool shows = true);
		// a white one that only has its alpha, 1 byte per pixel, for a quarter of the memory. update_texture() takes the same. a shader reads .a of it, the rest isn't white everywhere
		t_texture create_mask(const unsigned char* alpha, int width, int height, bool keep = true);
		void destroy_texture(t_texture texture); // the frame that's being built can still show it

		// the graphics device can be lost while the app runs: the driver is updated or restarts, or the gpu is unplugged. the next
		// frame makes it and everything on it again then, a t_texture stays the same
		inline bool device_lost = false;
		inline int devices_restored = 0;
		inline void (*on_device_restored)() = nullptr; // for textures made without keep
		void lose_device(const char* why); // the renderers call it. call it yourself to try what happens
		void recover_device(); // ui::begin() calls it

		// for poll(), and windows::open()
		bool on_screen();           // false when it's drawn off-screen
		float zoom();               // how much larger than the monitor's scale the ui is, style::set_scale() can make it so
		bool closed();              // by close()
		bool stays();               // stay_open() says so
		inline bool (*close_hides)() = nullptr; // tray()'s, the user closing the first window only hides it
		float frame_time();         // how long the monitor shows a frame, in seconds
		bool ready(float seconds);  // the last frame is on screen and the next can be drawn, waits for that as long. one that takes longer than a tenth of a second isn't waited for: a window that's covered may never show it. see low_latency
		void handle_events(float seconds); // of all windows, waits for one as long
		bool open_window(const char* title, t_vec2 pos, t_vec2 size, float zoom, bool apart, ui::t_state* state); // another one, for that state, which is the one being worked with. see windows::t_options. off-screen it's another image
		void close_window();        // what open_window() made
		void set_shown(bool shown); // for hide() and show(), of the one that's worked with. it comes back along with its next frame, in front
		void at_end(void (*f)());   // destroy() calls it, for parts of celosui that an app may not have
		void end_parts();
		void set_title(const char* title); // the system's name for it, see variables::title

		// renderer side of that
		bool renew_device(); // the device and everything the renderer has on it, but no textures. false when it couldn't be made, it can be called again
		void* make_texture(const unsigned char* pixels, int width, int height, int bytes); // the renderer's own handle, a t_texture points at one. bytes: of a pixel, 1 is only the alpha
		bool change_texture(void* native, const unsigned char* pixels, int image_width, int x, int y, int width, int height);
		void free_texture(void* native);
		bool remake_texture(t_texture texture, const unsigned char* pixels, int bytes); // the same size with other pixels, also in the frame that's being built. false when it couldn't be, it's as it was then
		uint64_t texture_version(t_texture texture); // another number whenever what it shows changed
		bool textures_loading(); // some still wait for their pixels, see create_texture()
		void finish_textures(const t_draw_data* shown); // the ones in it get their pixels, present() calls it. and one more that has them ready, so that the frame that shows it doesn't have to
		void free_destroyed_textures(); // once the frame that may show them is drawn
		void destroy_textures(); // all that are left, for destroy()

		// renderer side of effects
		bool replace_shader(const effects::t_shader& shader, const void* code, size_t size); // draws with this code from now on, false when it's not a shader the renderer can use and the old one stays
		void draw_effect(const t_drawlist* drawlist, const t_draw* command); // a t_draw_callback, switches to the shader of effects::commands[command->data]
		t_texture backdrop_texture(); // copy of the frame drawn so far, refreshed by every blur. null when the renderer can't copy the frame
	}

	namespace window {
		// the window moves by its titlebar and resizes by its edges
		void follow_mouse(); // at the start of a frame, ui::begin() calls it
		void drag();         // once it's drawn it knows what was clicked, ui::build() calls it
		bool over_edge(bool enabled); // the mouse is where it would resize the window, or already does. items there don't get it, core asks at the start of a frame
	}

	// more windows for an app:
	//   if (widgets::button("Settings")) windows::open("Settings", { 480.f, 360.f }, draw_settings);
	// that's all, platform::poll() shows them. draw_settings() is like the function ui::render() gets, and everything that's about a
	// window is about this one in there: platform::close() closes it. each has its own input, popups, tabs and scale, while the
	// style, the theme and variables::config are the app's. they close along with the first one
	namespace windows {
		struct t_options {
			t_vec2 pos = { FLT_MAX, FLT_MAX }; // on the screen. left out it's where it was closed the last time, or in the middle of the first one
			bool resizable = false;
			t_vec2 min_size = { 320.f, 200.f }; // at scale 1
			bool apart = false;                // has a place of its own in the taskbar, otherwise it stays above the first window and is minimized along with it
			bool own_look = false;             // its theme and everything else in style is its own and starts out as the default, for a preview of a theme or a tool. set it up in the function that draws it
		};
		void open(std::string_view title, t_vec2 size, std::function<void()> draw, const t_options& options = {}); // size at scale 1. one that's open already comes to the front. what follows a ## in the title isn't shown
		void close(std::string_view title);
		bool is_open(std::string_view title);
		void keep_places(); // all of them, the first one too, are where they were the next time the app starts, as large and maximized if they were. before platform::create()

		bool is_first();    // the window being drawn is the one platform::create() made
		std::string_view name(); // what it was opened with, empty for that one
		bool stays_above(); // it isn't, and not apart from it

		// for tests and the platform
		ui::t_state* state(std::string_view title); // its ui, for ui::within and ui::meanwhile. null when it isn't open
		bool step(bool draw = true); // a frame of each of them, see ui::show(). true when nothing moves in any of them
		void start();       // for platform::create(), nothing is left of what was done to the one before
		void destroy();     // all of them, platform::destroy() calls it
		void each(const std::function<void()>& f); // calls f for every window that's there, with its ui being the one that's worked with
		void happened();    // something came in for the one that's worked with, its next frame doesn't wait
		void make_calls();  // the ones ui::call() got since the last time
		struct t_place {
			t_vec2 pos, size; // on the screen, and at scale 1. while it's maximized that's what it goes back to. no size when it was never anything else
			bool maximized = false;
			bool operator==(const t_place&) const = default;
		};
		t_by_name<t_place>& places(); // where they were the last time, by their name. the first one doesn't have any
		void note_place(); // of the one that's worked with
		inline void (*keep_place)(std::string_view name, const t_place& place) = nullptr; // keep_places() has it, it's another one than before
		bool put_back(std::string_view name, bool resizable, t_vec2* pos, t_vec2* size); // to where it was, if that's still on a screen. true when it was maximized
	}
}