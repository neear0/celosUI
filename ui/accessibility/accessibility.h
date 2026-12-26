#pragma once
#include <atomic>
#include <mutex>

// for people who can't look at the ui or use it the way it's meant to: less movement, more contrast, and a description of
// what's on screen that screen readers get from the system (windows' ui automation, see win32/ui_automation.cpp, and linux'
// at-spi, see glfw/atspi.cpp).
// the widgets describe themselves, one of your own does it like this, with its name read out loud in mind:
//   const bool visible = core::add(rect, id);
//   if (accessibility::active) accessibility::item(accessibility::e_role::button, "Play");
//   if (!visible) return false;
namespace celosia::accessibility {
	enum e_setting { follow_system, off, on };
	inline e_setting reduced_motion = follow_system; // things are where they go at once, and what moves by itself stands still
	inline e_setting high_contrast = follow_system;  // only a few strong colors, nothing see-through and an outline around everything. the system's colors when it has some for this
	inline bool less_motion = false;   // what the two came to this frame, for what an app draws itself
	inline bool more_contrast = false;

	// the description. it's only made once something asks for it, active is false until then and none of it costs anything
	inline bool active = false;
	void listen(bool always); // makes it whether it's asked for or not, for tests and other readers
	void system_asks(bool on); // a reader of the system does, for the platform
	inline bool watched = false; // tools::open() does, every window has its own

	enum class e_role {
		window, group, text, image, button, checkbox, toggle, slider, number, text_box, progress,
		combo, color,       // open something
		list, option, row,  // option: one of a list to pick from, row: of a list that only shows something
		choices, choice,    // side by side
		tabs, tab,
		menu, menu_item, dialog, message,
		heading, link, // in a text. a heading's position is its level, from 1
		table, column, table_row, cell, // column: its name on top, pressing it sorts. a row can be picked and has its cells in it
	};
	enum e_state : unsigned int {
		state_disabled = 1 << 0, state_focusable = 1 << 1, state_focused = 1 << 2,
		state_hidden = 1 << 3,    // scrolled out of view
		state_on = 1 << 4,        // a checkbox, a toggle, a checked menu item
		state_picked = 1 << 5,    // the option, choice or tab that is
		state_opens = 1 << 6, state_open = 1 << 7,
		state_read_only = 1 << 8, state_password = 1 << 9, state_lines = 1 << 10, // of text
		state_checkable = 1 << 11, // a menu item
		state_repeats = 1 << 12,   // what it says is in the name of what it's in, reading it again is of no use
		state_many = 1 << 13,      // several of what's in it can be picked
	};

	struct t_about { // all of it optional
		const char* value = nullptr;  // as text
		const char* help = nullptr;   // more about it, tooltip() sets it too
		unsigned int state = 0;       // on, picked, opens and open, read_only, password, lines, checkable, many, hidden when that can't be seen from where it is. the rest is known
		float amount = 0.f, min = 0.f, max = 0.f, step = 0.f; // when max is over min
		int position = 0, count = 0;  // in a list that isn't all there, position from 1. the list itself only has the count
	};
	void item(e_role role, const char* label, const t_about& about = {}); // the last one core::add() got. without a label it's named after the text before it
	void name(const char* text); // of the last item, when what's on it doesn't say it
	void help(const char* text);
	void number(float amount, float min, float max, float step); // the last item is one
	void text_state(const std::string& text, int cursor, int anchor); // of the text box that's typed into, in bytes

	// what's described up to end() is in it
	enum e_place { place_here, place_in_last, place_on_top }; // in what's being filled, in the last item (a combo's list), or in the window whatever it's drawn in
	void begin(t_id id, e_role role, const char* label, const t_about& about = {}, e_place place = place_here);
	void begin_last(); // or in the last item itself: what's in a row
	void end();
	void extent(const t_rect& rect); // of what was begun last, otherwise it's around what's in it
	// what's drawn from here on is of the one with that id, which isn't the last one. or of what all that's in, with 0. only for tools::open()
	void drawing(t_id id = 0);
	t_id last_described(); // the id of the last one that item() or begin() told about, for drawing(). 0 when that's not needed

	void announce(const char* text, bool now = false); // read out loud once, now: over what's being read
	void announce_item(t_id id); // or what one is called that's described in this frame, when the keyboard isn't what goes there
	inline std::string announced; // the last one

	// the words for things that don't show any, for apps in another language
	inline struct t_words {
		const char* minimize = "Minimize", * maximize = "Maximize", * restore = "Restore", * close = "Close";
		const char* shade = "Saturation and brightness", * hue = "Hue", * alpha = "Opacity";
		const char* copy = "Copy code", * copied = "Copied", * table = "Table";
		const char* busy = "Busy", * done = "Done", * failed = "Failed"; // of a fold
		const char* unchanged = "%d unchanged lines", * unchanged_one = "1 unchanged line", * added = "Added", * removed = "Removed"; // in a diff
		const char* more = "%d more lines", * more_one = "1 more line"; // of code that's cut off
		const char* mistake = "Mistake"; // in a line of code
		const char* remove = "Remove %s"; // an attachment
		const char* ascending = "Ascending", * descending = "Descending"; // what a table is sorted by
		const char* place = "%d of %d"; // where a row is now that was moved
	} words;

	// the reader's side
	struct t_node {
		t_id id = 0;       // unique, and the same from frame to frame. an item's own
		e_role role = e_role::text;
		unsigned int state = 0;
		std::string name, value, help;
		float amount = 0.f, min = 0.f, max = 0.f, step = 0.f;
		int position = 0, count = 0;
		int cursor = -1, anchor = -1; // of a text box, in bytes
		t_rect rect;          // in the window, all of it whether it shows or not
		t_rect shown;         // the part that does, empty when state_hidden
		int parent = -1, first = -1, last = -1, next = -1, previous = -1; // in t_tree::nodes
		bool is_item = false; // it can be used
		t_id surface = 0;
		int level = 0;        // the popup level it's in
		bool floating = false;
		int unnamed = 0;      // how many of its children have no id of their own
		bool repeated = false; // one that came before it has the same id, so it can't be used
	};
	inline void (*watcher)(int index, const t_node& node) = nullptr; // for tools::open(): is told whose is what's drawn from there on, up to the next call. every window has its own
	struct t_tree {
		std::vector<t_node> nodes; // the first count of them are in use, the first is the window. what something is in comes before it
		int count = 0;
		std::vector<std::pair<t_id, int>> ids; // sorted
		const t_node* find(t_id id) const;
		const t_node* focused() const;
		const t_node* at(t_vec2 pos) const; // the innermost one there, popups are over the rest
		std::pair<int, int> position(const t_node& node) const; // which one of how many it is in what it's in, 0 of 0 when that says nothing
	};
	inline t_id repeated_id(t_id id, int n) { return hash_of(n, hash("##again", id)); } // of the one that comes with the same id for the nth time, from 1 on
	const t_node* suggested(const t_tree& tree); // the picked row of a list under a text box that keeps the keyboard, null when there's none. it's read out loud when it's another one
	const t_tree& tree(); // of the last frame, or the one before the keyboard went elsewhere until there's one after that

	// what can be done with one, the same for every reader
	bool is_picked_from(e_role role); // one of what's in it is the picked one
	bool can_be_picked(e_role role);
	bool can_press(const t_node& node);
	bool can_toggle(const t_node& node);
	bool has_range(const t_node& node); // a number that goes from min to max
	bool has_text(const t_node& node);  // with a cursor in it
	std::pair<int, int> word_at(const std::string& text, int at, bool letter = false); // from the start of the word or letter there up to the next one, in bytes. the ones a text box's cursor steps over

	// where something is in a table. a table has how many rows there are as its count, but in it are only the ones that show
	struct t_in_table {
		const t_node* table = nullptr, * row = nullptr, * cell = nullptr, * column = nullptr; // that it's in, or that it is itself. null when there's none, the table is when it isn't in one
		int at_row = -1, at_column = -1; // from 0, of all rows and of the columns that aren't hidden
	};
	t_in_table in_table(const t_tree& tree, const t_node& node);
	int columns_of(const t_tree& tree, const t_node& table);
	const t_node* column_of(const t_tree& tree, const t_node& table, int column); // its name
	const t_node* row_of(const t_tree& tree, const t_node& table, int row);
	const t_node* cell_of(const t_tree& tree, const t_node& table, int row, int column);

	enum class e_action { none, press, open, close, focus, show, set_number, set_text, select, pick_more }; // pick_more: or less, along with what's picked already
	struct t_action {
		e_action what = e_action::none;
		t_id id = 0;
		std::string text = {};
		double number = 0.0;
		int from = 0, to = 0; // select, in bytes
	};
	void perform(t_action action); // in one of the next frames

	// for threads other than the ui's. every window has one, it's theirs for as long as they want it
	struct t_description {
		t_tree trees[2];
		int current = 0;               // the one of the last frame, the other is being made
		std::vector<t_action> actions; // to come
		const t_tree& tree() const { return trees[current]; } // with tree_mutex locked
		void perform(t_action action);
	};
	inline std::mutex tree_mutex;
	std::shared_ptr<t_description> description(); // of the ui that's worked with

	// the widgets' side of the last four, asked every frame. true when it's for them
	bool given_number(t_id id, double* number);
	bool given_text(t_id id, std::string* text);
	bool given_selection(t_id id, int* from, int* to);
	bool given_more(t_id id); // it's pressed as well then
	// what's scrolled by other means than the one it's in brings it into view when one of what it described since then is asked for
	int described();
	bool wanted_in_view(int since);

	void new_frame(); // for ui::begin()
	void end_frame(bool stayed); // for core::end_frame(), whether the keyboard is where it was after the frame before
}
