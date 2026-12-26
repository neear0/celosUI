#pragma once
#include <type_traits>

// the look of every widget: its colors for each state, sizes and speeds. a theme (style::themes::t_theme) has one of each,
// so they can be changed in a theme, or for a scope:
//   style::themes::dark.button.fill.hovered = tones::accent;             in the theme, before it's set
//   style::scoped look(style::themes::active.button.glow_size, 16.f);    up to the end of the scope
// sizes are in pixels at scale 1. everything in here is a float, themes ease from one to the other number by number
namespace celosia::style {
	namespace tones {
		struct t_role { // one of the theme's own colors, or of the ones worked out from the accent. it can be given to a draw list as it is
			int index;
			operator t_color() const; // what it is this frame
			operator t_rgba() const;
			constexpr operator std::ptrdiff_t() const { return index; } // in the arrays of all of them
		};
		inline constexpr t_role accent{ 0 };
		inline constexpr t_role accent_end{ 1 }; // the other end of the accent's gradient
		inline constexpr t_role on_accent{ 2 };  // dark or white, whichever stands out more from the accent
		inline constexpr t_role text{ 3 };
		inline constexpr t_role idle{ 4 }, hovered{ 5 }, held{ 6 }, active{ 7 }; // of the frames
		inline constexpr t_role panel{ 8 };      // t_theme::background_darker
		inline constexpr t_role frame{ 9 };      // t_theme::frame_fill
		inline constexpr t_role background{ 10 };
		inline constexpr t_role window{ 11 };    // the background as the window draws it, see window::background_color()
		inline constexpr const char* names[] = { "accent", "accent_end", "on_accent", "text", "idle", "hovered", "held", "active", "panel", "frame", "background", "window" };
		inline constexpr int role_count = count(names);
		inline t_vec4 colors[role_count]; // what they are this frame, style::apply() fills it in
	}

	// a color made of the theme's: it follows when they change, also while a theme eases into another.
	//   t_tone(tones::text).alpha(0.25f), t_tone(tones::idle).mix(tones::text, 0.12f), or any t_color
	struct t_tone {
		float color[tones::role_count] = {};   // how much of each of the theme's colors is in it
		float opacity[tones::role_count] = {}; // and of their alphas
		float add[4] = {};                     // a color of its own

		t_tone() {}
		t_tone(tones::t_role role) { color[role.index] = opacity[role.index] = 1.f; }
		t_tone(const t_vec4& own) { add[0] = own.x; add[1] = own.y; add[2] = own.z; add[3] = own.w; }
		t_tone(const t_color& own) : t_tone(own.value) {}
		t_tone alpha(float alpha) const;                   // the same color with this alpha
		t_tone mix(const t_tone& other, float amount) const; // some of the way to other, with its own alpha
		t_tone brightness(float factor) const;
		t_vec4 get() const; // what it is this frame, faded by style::opacity
		operator t_color() const { return get(); }
		operator t_rgba() const { return packed(get()); }
	};
	inline tones::t_role::operator t_color() const { return t_tone(*this).get(); }
	inline tones::t_role::operator t_rgba() const { return packed(t_tone(*this).get()); }
	inline float opacity = 1.f; // of what's drawn with tones, widgets::disabled lowers it
	namespace tones { // as text, like in a theme's file: "accent alpha 0.3", "0.8 idle + 0.2 text", "#FF8000"
		bool read(t_tone& tone, std::string_view text); // false when it isn't one, tone stays as it was
		std::string write(const t_tone& tone);
	}

	struct t_states {
		t_tone idle, hovered, held;
		const t_tone& get(bool is_hovered, bool is_held) const { return is_held ? held : is_hovered ? hovered : idle; }
	};

	struct t_look {
		using t = t_tone;
		struct t_button {
			t_states fill = { t(tones::idle).mix(tones::panel, 0.25f), t(tones::hovered).mix(tones::panel, 0.25f), t(tones::held).mix(tones::panel, 0.25f) }; // a bit towards the panel color, darker than the border on dark themes and lighter on light ones
			t_states border = { t(tones::idle).mix(tones::text, 0.12f), t(tones::hovered).mix(tones::text, 0.12f), t(tones::held).mix(tones::text, 0.12f) }; // a little towards the text color, so the button shows over a dark desktop through the os blur
			t_tone text = tones::text;
			t_tone glow = t(tones::accent).alpha(0.35f); // around it while it's hovered
			float glow_size = 8.f;
		} button;
		struct t_tab {
			t_states border = { tones::idle, tones::hovered, tones::held };
			t_tone border_active = tones::accent;
			t_tone text = tones::text;
			t_tone glow = t(tones::accent).alpha(0.5f); // around the active one
			float glow_size = 10.f;
		} tab;
		struct t_checkbox {
			t_states border = { t(tones::text).alpha(0.25f), t(tones::text).alpha(0.45f), t(tones::text).alpha(0.3f) }; // faint, so an unchecked box shows over the os blur and on both themes
			t_tone border_on = tones::accent;
			t_tone mark = tones::accent;
			t_tone text = tones::text;
			float size = 1.15f; // of the box, in heights of the text
		} checkbox;
		struct t_toggle {
			t_states track = { t(tones::text).alpha(0.12f), t(tones::text).alpha(0.22f), t(tones::text).alpha(0.22f) };
			t_tone track_on = t(tones::accent).alpha(1.f);
			t_tone knob = t(tones::text).alpha(0.9f);
			t_tone knob_on = tones::on_accent;
			t_tone text = tones::text;
			t_tone glow = t(tones::accent).alpha(0.25f); // while it's on
			t_tone glow_hovered = t(tones::accent).alpha(0.4f);
			float glow_size = 8.f;
			float height = 0.6f;     // of a frame's
			float width = 1.8f;      // in heights of the track
			float knob_gap = 3.f;    // around the knob
			float knob_held = 0.85f; // how big the knob is while it's held
			float speed = 12.f;
		} toggle;
		struct t_slider {
			t_states track = { t(tones::text).alpha(0.12f), t(tones::text).alpha(0.22f), t(tones::text).alpha(0.22f) };
			t_tone fill = tones::accent; // up to the knob
			t_tone knob = tones::accent;
			t_tone knob_border = t(tones::text).alpha(0.9f);
			t_tone text = tones::text;
			t_tone value = tones::text;
			t_tone glow = t(tones::accent).alpha(0.5f);
			float glow_size = 8.f;
			float track_height = 4.f;
			float knob_size = 5.f;       // its radius
			float knob_size_held = 7.f;
			float knob_border_size = 2.f;
		} slider;
		struct t_segmented {
			t_tone fill = tones::idle;
			t_tone border = t(tones::idle).mix(tones::text, 0.12f);
			t_tone hover = t(tones::text).alpha(0.08f); // over the segment the mouse is on
			t_tone pill = t(tones::accent).alpha(1.f);  // on the picked one
			t_tone text = tones::text;
			t_tone text_on = tones::on_accent;          // over the pill
			t_tone glow = t(tones::accent).alpha(0.35f);
			float glow_size = 6.f;
			float pill_gap = 3.f;
			float speed = 14.f; // of the pill
		} segmented;
		struct t_combo {
			t_tone fill = tones::idle;
			t_states border = { t(tones::idle).mix(tones::text, 0.12f), t(tones::hovered).mix(tones::text, 0.12f), tones::held };
			t_tone border_open = tones::accent;
			t_tone arrow = t(tones::text).alpha(0.7f);
			t_tone arrow_open = tones::accent;
			t_tone text = tones::text;
			t_states row = { tones::window, tones::hovered, t(tones::accent).brightness(0.5f) }; // in the popup
			t_tone row_picked = tones::accent;
		} combo;
		struct t_text_box { // and number()
			t_tone fill = tones::idle;
			t_states border = { t(tones::idle).mix(tones::text, 0.12f), t(tones::hovered).mix(tones::text, 0.12f), t(tones::hovered).mix(tones::text, 0.12f) };
			t_tone border_editing = tones::accent;
			t_tone text = tones::text;
			t_tone hint = t(tones::text).alpha(0.4f);
			t_tone selection = t(tones::accent).alpha(0.4f);
			t_tone cursor = tones::accent;
			t_states scrollbar = { t(tones::text).alpha(0.25f), t(tones::text).alpha(0.45f), t(tones::text).alpha(0.6f) }; // of an area
			float cursor_width = 1.5f;
			float blink = 0.53f; // seconds the cursor is on and then off, 0 keeps it on
		} text_box;
		struct t_swatch { // swatches() and color_edit()
			t_tone ring = t(tones::text).alpha(0.9f); // around the picked one
			t_tone text = tones::text;
			float ring_size = 2.f;
			float ring_gap = 4.f; // how much smaller the picked one gets
			float glow = 0.5f;    // how strong a hovered one glows in its own color
			float glow_size = 8.f;
		} swatch;
		struct t_picker {
			float square = 160.f;
			float bar = 14.f;
			float gap = 8.f;
		} picker;
		struct t_popup {
			t_tone tint = t(tones::panel).alpha(0.6f); // of its glass, the alpha is how much
			t_tone border = t(tones::text).alpha(0.f); // see-through, there is none
			float border_size = 1.f;
		} popup;
		struct t_tooltip {
			t_tone text = tones::text;
			float delay = 0.5f;   // seconds the mouse is on it before
			float width = 280.f;  // longer text wraps
		} tooltip;
		struct t_menu {
			t_states row = { t(tones::hovered).alpha(0.f), tones::hovered, t(tones::accent).brightness(0.5f) };
			t_tone text = tones::text;
			t_tone shortcut = t(tones::text).alpha(0.5f); // and the arrow of a sub menu
			t_tone check = tones::accent;
			t_tone separator = t(tones::text).alpha(0.12f);
			float delay = 0.2f; // seconds until a sub menu opens
		} menu;
		struct t_dialog {
			t_tone behind = t_color(0, 0, 0, 130); // over the rest of the window
			t_tone title = tones::text;
		} dialog;
		struct t_toast {
			t_tone text = tones::text;
			t_tone kinds[4] = { tones::accent, t_color(80, 180, 100), t_color(230, 170, 50), t_color(220, 70, 70) }; // the bar on the left, by e_toast
			float width = 300.f;
			float bar = 3.f;
			float gap = 8.f; // between two
			float speed = 12.f;
		} toast;
		struct t_progress {
			t_tone track = t(tones::text).alpha(0.12f);
			t_tone fill = tones::accent;
			t_tone text = tones::text;
			float height = 6.f;
			float speed = 0.8f; // of the piece when it isn't known how far it is, trips a second
		} progress;
		struct t_spinner {
			t_tone track = t(tones::text).alpha(0.12f);
			t_tone arc = tones::accent;
			t_tone text = tones::text;
			float thickness = 2.f;
			float speed = 1.f; // turns a second
		} spinner;
		struct t_underline_tabs {
			t_states text = { t(tones::text).alpha(0.6f), t(tones::text).alpha(0.85f), tones::text };
			t_tone text_active = tones::text;
			t_tone line = tones::accent;
			t_tone track = t(tones::text).alpha(0.12f); // under all of them
			float thickness = 2.f;
			float gap = 20.f; // between two names
			float speed = 14.f;
		} underline_tabs;
		struct t_icon_button {
			t_states fill = { t(tones::hovered).alpha(0.f), tones::hovered, tones::held };
			t_states icon = { t(tones::text).alpha(0.7f), tones::text, tones::text };
		} icon_button;
		struct t_fold {
			t_states fill = { t(tones::text).alpha(0.f), t(tones::text).alpha(0.06f), t(tones::text).alpha(0.1f) };
			t_tone text = tones::text;
			t_tone about = t(tones::text).alpha(0.55f); // more about it, and the value at its end
			t_tone arrow = t(tones::text).alpha(0.55f);
			t_tone done = t_color(80, 180, 100);
			t_tone failed = t_color(220, 70, 70);
			float speed = 14.f; // it opens and closes
		} fold;
		struct t_card {
			t_tone fill = t(tones::text).alpha(0.05f);
			t_tone border = t(tones::text).alpha(0.1f);
			float border_size = 1.f;
			float padding = 12.f;
		} card;
		struct t_ask { // a card with a question
			t_tone border = t(tones::accent).alpha(0.6f);
			t_tone question = tones::text;
			t_states fill = { tones::accent, t(tones::accent).mix(tones::text, 0.15f), t(tones::accent).brightness(0.85f) }; // of the first answer
			t_tone text = tones::on_accent;
			float wait = 0.5f; // seconds until it can be answered
		} ask;
		struct t_markdown {
			t_tone text = tones::text;
			t_tone heading = tones::text;
			t_states link = { tones::accent, tones::accent, t(tones::accent).alpha(0.7f) };
			t_tone link_line = t(tones::accent).alpha(0.4f); // under it, in its own color while the mouse is on it
			t_tone code = tones::text;                       // in a line of text
			t_tone code_fill = t(tones::text).alpha(0.1f);
			t_tone block = tones::text;                      // code on its own
			t_tone block_fill = tones::idle;
			t_tone block_border = t(tones::text).alpha(0.1f);
			t_tone language = t(tones::text).alpha(0.5f);    // over it
			t_tone quote = t(tones::text).alpha(0.7f);
			t_tone quote_bar = t(tones::text).alpha(0.25f);
			t_tone marker = t(tones::text).alpha(0.6f);      // the bullets and numbers of a list
			t_tone line = t(tones::text).alpha(0.15f);       // across, and between the rows of a table
			t_tone selection = t(tones::accent).alpha(0.4f);
			float headings[6] = { 1.5f, 1.3f, 1.15f, 1.f, 1.f, 0.875f }; // how large the six kinds are, in heights of the text
			float code_size = 0.875f;  // the same for code
			float line_gap = 3.f;      // between two lines of a text
			float code_line_gap = 2.f; // and of code on its own
			float gap = 10.f;          // between two blocks
			float gap_items = 5.f;     // between the items of a list that's written without empty lines
			float gap_heading = 18.f;  // over a heading
			float indent = 24.f;       // of a list's items
			float quote_indent = 14.f;
			float quote_width = 3.f;
			float code_gap = 4.f;      // left and right of code in a line, in its fill
			float block_padding = 12.f;
			float cell_padding = 10.f; // left and right of what's in a table
			float cell_gap = 6.f;      // over and under it
		} markdown;
		struct t_code { // the words in code (code/code.h), what isn't one of these is in markdown.block's color
			t_tone keyword = t(tones::accent).mix(tones::text, 0.2f);
			t_tone type = t(t_color(60, 170, 170)).mix(tones::text, 0.35f);
			t_tone function = t(t_color(85, 140, 235)).mix(tones::text, 0.4f);
			t_tone text = t(t_color(105, 175, 95)).mix(tones::text, 0.35f); // in quotes
			t_tone value = t(t_color(225, 140, 60)).mix(tones::text, 0.35f);
			t_tone comment = t(tones::text).alpha(0.6f);
			t_tone special = t(t_color(205, 100, 175)).mix(tones::text, 0.4f);
		} code;
		struct t_diff { // on markdown.block_fill
			t_tone added = t_color(80, 180, 100, 38);        // behind a line
			t_tone removed = t_color(220, 70, 70, 38);
			t_tone added_words = t_color(80, 180, 100, 89);  // and behind the words that changed in it
			t_tone removed_words = t_color(220, 70, 70, 89);
			t_tone plus = t(t_color(80, 180, 100)).mix(tones::text, 0.3f); // the signs before the lines, and how many there are
			t_tone minus = t(t_color(220, 70, 70)).mix(tones::text, 0.3f);
			t_tone number = t(tones::text).alpha(0.45f);
			t_tone name = tones::text;                       // over it all
			t_states fold = { t(tones::text).alpha(0.05f), t(tones::text).alpha(0.1f), t(tones::text).alpha(0.07f) }; // lines that didn't change
			t_tone fold_text = t(tones::text).alpha(0.6f);
		} diff;
		struct t_files { // the window to pick files in, where the system has none
			t_states row = { t(tones::text).alpha(0.f), t(tones::text).alpha(0.06f), t(tones::text).alpha(0.1f) };
			t_tone row_picked = t(tones::accent).alpha(0.35f);
			t_tone text = tones::text;
			t_tone about = t(tones::text).alpha(0.55f); // sizes and dates
			t_tone folder = tones::accent;              // the icons
			t_tone file = t(tones::text).alpha(0.55f);
		} files;
		struct t_table {
			t_states row = { t(tones::text).alpha(0.f), t(tones::text).alpha(0.06f), t(tones::text).alpha(0.1f) };
			t_tone row_picked = t(tones::accent).alpha(0.35f);
			t_tone stripe = t(tones::text).alpha(0.f);  // over every other row, see-through there are none
			t_tone text = tones::text;
			t_tone faint = t(tones::text).alpha(0.55f); // in a column that isn't as important, and what it says when it's empty
			t_tone check = tones::accent;               // where a bool is true
			t_states column = { t(tones::text).alpha(0.f), t(tones::text).alpha(0.06f), t(tones::text).alpha(0.1f) }; // on top, a click sorts by it
			t_tone column_moved = t(tones::panel).mix(tones::text, 0.12f); // while it's dragged somewhere else
			t_tone name = t(tones::text).alpha(0.55f);  // of a column
			t_tone line = t(tones::text).alpha(0.12f);  // under the names and between them
			t_tone edge = tones::accent;                // between two columns while it's pulled at
		} table;
		struct t_drop { // on what takes files or what's dragged, while something that fits is on its way
			t_tone fill = t(tones::accent).alpha(0.08f);
			t_tone border = t(tones::accent).alpha(0.5f);
			t_tone fill_over = t(tones::panel).mix(tones::accent, 0.25f).alpha(0.92f); // where the mouse is
			t_tone fill_here = t(tones::accent).alpha(0.18f); // the same where it says nothing, what's under it shows
			t_tone border_over = tones::accent; // and the line between two widgets
			t_tone text = tones::text; // is only there
			float faint = 0.35f; // so much of a widget is left at its place while it's taken along
			float border_size = 2.f;
			float speed = 16.f; // it fades in and out
		} drop;
		struct t_picture {
			t_tone fill = t(tones::text).alpha(0.05f);  // where it's going to be while it's read, and when it can't be shown
			t_tone text = t(tones::text).alpha(0.55f);  // its name then
			t_tone border = t(tones::text).alpha(0.1f); // around one that nothing shows through
			t_states over = { t(tones::text).alpha(0.f), t(tones::text).alpha(0.1f), t(tones::text).alpha(0.2f) }; // on one that can be clicked
			float border_size = 1.f;
			float speed = 10.f; // it fades in
		} picture;
		struct t_attachment { // a file in widgets::attachments()
			t_states fill = { t(tones::text).alpha(0.05f), t(tones::text).alpha(0.1f), t(tones::text).alpha(0.07f) };
			t_tone border = t(tones::text).alpha(0.1f);
			t_tone text = tones::text;
			t_tone about = t(tones::text).alpha(0.55f); // its kind, and the icon
			t_states remove = { t(tones::panel).alpha(0.85f), tones::accent, t(tones::accent).brightness(0.85f) }; // the button that takes it away
			t_states cross = { tones::text, tones::on_accent, tones::on_accent };
			t_tone track = t(tones::text).alpha(0.2f);  // of the line that says how much of it was sent
			t_tone sent = tones::accent;
			t_tone behind = t(tones::background).alpha(0.6f); // over a picture meanwhile
			t_tone failed = t_color(220, 70, 70);
			float border_size = 1.f;
			float size = 56.f;
			float width = 200.f; // at most, of one that isn't a picture
		} attachment;
		struct t_scrollbar {
			t_tone track = tones::panel;
			t_states grab = { tones::idle, t_vec4(0.41f, 0.41f, 0.41f, 1.f), t_vec4(0.51f, 0.51f, 0.51f, 1.f) };
		} scrollbar;
		struct t_ring { // around the item the keyboard is on
			t_tone color = tones::accent;
			float gap = 3.f;
			float thickness = 2.f;
			float speed = 18.f;
		} focus;
		struct t_groupbox {
			t_tone fill = tones::panel;
			t_tone title_start = tones::accent; // the title's gradient, or the line under it with the minimal style
			t_tone title_end = tones::accent_end;
			t_tone title_minimal = tones::frame; // the title's bar with the minimal style
			t_tone text = tones::text;           // with the minimal style, over the gradient it's dark or white
			t_tone border = t(tones::text).alpha(0.f); // around it with its title, see-through there is none
			float border_size = 1.f;
			float slide = 0.15f; // how fast the gradient slides back and forth, 0 for still
		} groupbox;
		struct t_titlebar {
			t_tone fill = tones::panel;
			t_tone text = tones::text;
			t_tone accent = tones::accent; // variables::title::accent
			t_states button = { t(tones::hovered).alpha(0.f), tones::hovered, tones::held }; // behind minimize and maximize, see style::titlebar::buttons
			t_states close = { t(t_color(200, 50, 50)).alpha(0.f), t_color(200, 50, 50), t_color(160, 40, 40) };
			t_states icon = { t(tones::text).alpha(0.7f), tones::text, tones::text };
			t_tone close_icon = t_color(255, 255, 255); // while it's hovered
		} titlebar;
		struct t_snap { // on the screen, where the window goes when it's let go at the edge. see platform::snapping
			t_tone fill = t(tones::accent).alpha(0.2f);
			t_tone border = t(tones::accent).alpha(0.8f);
			float border_size = 2.f;
			float rounding = 8.f;
			float gap = 8.f;    // how much smaller than the place it shows it is, on every side
			float speed = 16.f; // it fades in and out
		} snap;
		struct t_effects { // how strong they are, on top of what each widget has. one at 0 isn't drawn at all and costs nothing
			float glow = 1.f;       // around what's hovered, picked or on
			float glass = 1.f;      // popups, panels and the window, at 0 they're opaque
			float gradient = 1.f;   // at 0 it's the first of its colors
			float grain = 1.f;      // window::noise
			float background = 1.f; // the shader background, at 0 it's the theme's color and nothing moves
		} effects;
		float disabled = 0.4f;    // how much of a disabled widget shows
		float color_speed = 10.f; // hover and press colors ease by this, most of the way in about a quarter second
	};
	static_assert(std::is_trivially_copyable_v<t_look> && sizeof(t_look) % sizeof(float) == 0);

	// a value that's different until the end of the scope, for a part of the window or one widget
	template<class T> struct scoped {
		T& value;
		T before;
		scoped(T& value, std::type_identity_t<T> with) : value(value), before(value) { value = with; }
		~scoped() { value = before; }
		scoped(const scoped&) = delete;
	};
}
