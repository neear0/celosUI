#pragma once

// what the widgets are built on: ids, the mouse over items, the layout of a surface and the surfaces themselves (the
// window, scroll areas in it and popups over it, see widgets.h), each with its own draw list. ui::begin() starts a frame
// with new_frame(), ui::end() finishes it with end_frame() and hands draw_data() to the platform.
// positions are in units of ui::size from the window's top left, like the draw lists
namespace celosia::core {
	void new_frame();        // after input::new_frame(): what the mouse is over
	int frame();             // counts up with new_frame()
	void end_frame();        // popups clicked away from close, the keyboard moves, the draw lists go into draw_data()
	t_draw_data* draw_data(); // this frame's, in the order the surfaces were drawn

	// for tools::open(), every window has its own
	inline std::function<void()> over; // draws over everything else in the window, the mouse goes through it
	inline void (*trials)(void (*window)()) = nullptr; // ui::build() calls it before the next frame, it can build some that nobody sees with try_out() to find out what something changes
	void try_out(void (*window)(), const std::function<void()>& look = nullptr); // look: what's in the draw lists, before all of it is as it was again
	inline bool trial = false; // one of those is being built. nothing comes in, the time stands still and what eases is there at once

	// an item's id is its label hashed with the ids pushed in the surface it's in, "##" and what follows included.
	// every surface starts from its own id, so the same label in two surfaces makes two ids
	t_id id(const char* label);
	t_id id(int n);
	void push_id(const char* label);
	void push_id(int n);
	void pop_id();

	// two items with the same id in a frame get in each other's way: only the first can be clicked, and two scroll areas
	// overwrite each other's content. debug builds log each such id once, tell them apart with "##" or push_id()
	void repeated_id(t_id id);
	int repeated_ids(); // how many were logged so far, always 0 in release builds

	// a ui from the right, ui::right_to_left. it's laid out, drawn and clicked as if it began on the left, and the finished frame is
	// mirrored. only texts and pictures are the right way round. so a widget of an app's own is from the right along with the others
	bool mirrored();              // what's being drawn will be, false in a from_left
	int arrow(int key);           // keys::left for keys::right and the other way around when it is, for keys that move something sideways
	t_vec2 in_window(t_vec2 pos); // where something being drawn will be in the window, for what the system is told
	t_rect in_window(const t_rect& rect);
	t_vec2 from_window(t_vec2 pos); // the other way around, input::mouse_pos() is the mouse with it
	t_rect from_window(const t_rect& rect);
	t_rect window_rect();         // the whole window, where something being drawn has to be to fill it

	// what's between left and right stays as it is from the left, up to the end of the scope: a chart, a check mark, code. widgets in it
	// too, with everything in them. where nothing is mirrored it does nothing
	//   const core::from_left chart(min.x, max.x);
	struct from_left {
		from_left(); // all the room from the cursor on
		from_left(float left, float right);
		~from_left();
		from_left(const from_left&) = delete;
	private:
		void begin(float left, float right);
		t_drawlist* drawlist = nullptr; // null when it does nothing
		int vertices = 0, constants = 0, batched = 0; // what's in the lists from there on was drawn in it
	};

	t_typeface* font();       // what text is drawn in when no font is given, the "default" font
	float font_size();
	float frame_height(); // font_size() with the frame padding above and below it, how tall a frame is

	// layout of the surface being filled. the cursor is where the next item goes, layout() takes the room of an item there
	// and moves the cursor to the next line, same_line() puts the next item right of the last one instead
	t_drawlist* drawlist();
	t_vec2 cursor();
	void set_cursor(t_vec2 local); // from the surface's top left, scrolled along with its content
	void set_cursor(float x, double y); // the same, for what's so far down that a float would miss it
	void same_line(float spacing = -1.f); // spacing -1 is style::general::spacing.x
	t_vec2 available();  // from the cursor to the right and bottom of the surface's content
	t_vec2 room();       // the same without the margin a groupbox keeps on its right, for what's as wide as it can be
	float item_width();  // how wide a frame is by default, 65% of the surface's width
	float item_width(float label); // the same with a label that wide next to it: in a cell of layout::row() both together fill the cell
	float fill_width(float width); // how wide something is that fills a cell, width outside of one or in one that fits what's in it
	float line_end();    // where the surface's content ends on the right
	float text_offset(); // how far under the cursor the text of the items on this line sits, text after them lines up with it
	t_vec2 item_size(t_vec2 size, float default_w, float default_h); // a 0 takes the default, a negative is that far from the content's right or bottom
	// text_baseline: how far down the item its text sits, for lining up the text of the items on a line, -1 when it has none
	void layout(const t_vec2& size, float text_baseline = -1.f);
	void layout(const t_rect& bb, float text_baseline = -1.f);

	// items. add() says where an item is, false when it can't be seen: it's then neither drawn nor can it be used. id 0 for
	// one that only shows something. button() is the mouse on an item: hovered while the mouse is over it (and no other item is
	// held), held from a click on it until the button goes up, true the frame it goes up over it, or enter or space was pressed
	// on it. item_no_focus: the keyboard skips it (a scrollbar, a drag area, a row of choices whose choices take it)
	// item_text: it takes text, see edit(). item_moves: it goes along with the mouse while it's held, a slider or a scrollbar, so the
	// row it's in doesn't
	enum e_item_flags { item_none = 0, item_no_focus = 1 << 0, item_text = 1 << 1, item_moves = 1 << 2 };
	bool add(const t_rect& bb, t_id id, int flags = item_none);
	bool hoverable(const t_rect& bb, t_id id);
	struct t_last {
		t_id id = 0;
		t_rect rect;
		struct t_surface* surface = nullptr;
		bool takes_focus = false;
		const struct t_surface* on_it = nullptr; // what scrolls in it, the mouse is on the item there too: the lines of a text area
		t_vec2 menu_at = t_vec2(-1.f, -1.f);     // where the keyboard opens a menu for it: at the cursor of a text box. under it while that's below 0
		int vertices = 0, indices = 0, areas = 0; // what was in the surface's draw list and its children before it was drawn, the ones after them are its
	};
	inline t_last last;      // the last item added, for what goes with the widget before it: a tooltip, a menu
	bool over_last(bool whatever_is_held = false); // the mouse is on it, also when it's disabled or only shows something. whatever_is_held: also while something else is
	bool asks_for_menu();    // a right click on it, unless that was on a text box in it: a row that's being renamed
	bool button(const t_rect& bb, t_id id, bool* hovered = nullptr, bool* held = nullptr, int flags = item_none);
	t_id active();       // the item being held, 0 when there's none
	inline bool disabled = false; // items being added can't be used, see widgets::disabled
	inline bool passed_over = false; // tab and the arrows don't stop at items being added, the keyboard only gets there by a click or focus(). all rows of a table but one
	bool activated(t_id id); // it was clicked this frame
	bool only_pressed(); // what's held only waits for being let go, it neither moves nor takes text. or it's nothing, a click next to all items
	void keeps_mouse();  // it does move, although it wasn't added with item_moves
	void let_go();       // what's held isn't anymore, and that was no click. nothing else is either until the button goes up
	void hover(t_id id); // hovered whatever button() said, for one dragged outside of itself (the scrollbar)

	// what items remember between frames, by an id. a number, a position or something as small
	void keep_bytes(t_id id, uint64_t bytes);
	bool kept_bytes(t_id id, uint64_t* bytes);
	template<class T> void keep(t_id id, const T& value) {
		static_assert(sizeof(T) <= 8 && std::is_trivially_copyable_v<T>);
		uint64_t bytes = 0;
		memcpy(&bytes, &value, sizeof(T));
		keep_bytes(id, bytes);
	}
	template<class T> T kept(t_id id, T otherwise) { // otherwise when nothing was kept for it
		if (uint64_t bytes; kept_bytes(id, &bytes))
			memcpy((void*)&otherwise, &bytes, sizeof(T));
		return otherwise;
	}

	// the keyboard: tab and shift+tab go through the items in the order they're drawn, the arrows to the nearest one that way,
	// enter and space press the one it's on, escape closes the popup it's in and goes back to what opened it. it scrolls what
	// it moves to into view, a ring in the accent shows where it is. a click puts it on the item clicked and hides the ring
	inline bool keyboard_nav = true; // off, the keys do nothing but close popups, the demo's Appearance tab switches it
	bool focused(t_id id);            // the keyboard is on it, with the ring showing
	bool has_keyboard(t_id id);       // it's on it, whether the ring shows or not
	bool focus_key(t_id id, int key, bool ring = true); // focused(id) and key was pressed, which then doesn't move the keyboard or press it: a slider takes left and right. ring false: has_keyboard() is enough, after a click
	bool step_value(t_id id, float* v, float from, float to, float step, bool upright = false); // the keys that change a value: left and right, or up and down, with shift ten steps, page up and page down too, home and end go to from and to. true when they did
	bool key_taken(int key);          // focus_key() did, in this frame
	int item_count();                    // how many items the keyboard can go to were added so far this frame
	t_id item_at(int index);             // of those
	bool keyboard_in(int from);          // it's on one of those added since item_count() was from, whether the ring shows or not
	int keyboard_from();                 // the item_count() the one it's on had in front of it in the last frame, -1 when there was none
	bool keyboard_goes(t_id surface, float* y); // page down or the like sent that one on, the keyboard goes to what's at y then. it isn't there yet, so that's as things are now
	void default_focus(t_id id);      // where the keyboard starts in a popup opened with it, the combo's picked item

	// for accessibility::perform()
	void press(t_id id);              // like enter on it, in the frame about to start
	void focus(t_id id);              // the keyboard goes there at the end of the frame
	void show(t_id surface, const t_rect& rect); // scrolls so that it shows. a list that would stay at its end doesn't that frame
	inline t_id reached = 0;          // the item add() is true for this frame wherever it is
	t_id keyboard_item();             // what it's on, whether the ring shows or not, 0 when that's gone or under a popup
	bool keyboard_shows();            // the ring did in the last frame, so enter, space and the arrows are for what it's on

	// the item being typed into. a click on one with item_text or the keyboard reaching it starts it, a click elsewhere, tab and
	// escape end it. it gets every other key (input::typed()), so the arrows, enter and space don't move the keyboard then
	void edit(t_id id);    // from the app: core::edit(core::id("Name")) puts the keyboard in that text box, 0 in none
	bool editing(t_id id);
	t_id edited();         // the one it is, 0 for none. it can't be used while it's measured, but this knows then too
	// what goes with a text box takes these from it, called every frame: up, down, enter, tab and escape without shift or ctrl
	void take_keys();
	const std::vector<int>& taken_keys(); // this frame
	bool typing();            // something is being typed into, an app's own shortcuts are best left alone then
	inline const char* typed_into = nullptr; // while typing(): where the text of a text box with a single line is in memory, null for others. a table that finds it takes the keys that the box has no use for
	void text_cursor(const t_rect& rect); // where in the window it types, every frame, the input method's window goes there

	// surfaces, what widgets.h's window, scroll_area and popup are made of
	struct t_surface;
	struct t_surface_place { // all of one but what's drawn on it
		enum e_kind { window, scroll_area, popup };
		e_kind kind = window;
		t_id id = 0;
		t_surface* parent = nullptr;       // what a scroll area is in
		std::vector<t_surface*> children;  // the scroll areas in it this frame, in the order they were begun
		std::vector<t_id> id_stack;
		int frame = -1;      // the last frame it was begun in
		bool floating = false; // over everything and under the mouse whatever popups are open: toasts, suggestions
		t_last before;       // the last item in what was filled before it
		bool shown = false;  // drawn this frame. a popup isn't on the frame it opens, its size comes from what's in it
		double last_used = 0.0;

		t_vec2 pos, size, padding;
		t_rect inner;        // pos to pos + size without the scrollbar
		t_rect clip;         // what items are clipped to
		t_rect rect() const { return t_rect(pos, pos + size); }
		t_rect hover_rect;   // where it can be hovered, cut off where what it's in ends. of the ui, not in a from_left
		t_rect work;         // where its content goes
		float item_width = 0.f;

		// scrolling, vertical only. content is what last frame's items took up. in doubles, because 16 million pixels down a float only has every other one
		float content_width = 0.f;
		double content_height = 0.0;
		bool content_known = false; // it came with begin_surface()
		double scroll = 0.0, scroll_max = 0.0;
		double scroll_target = 0.0, scroll_eased = 0.0; // where it's heading and where it is on the way
		bool sent = false;   // by show(), this frame
		bool to_side = false; // what's in it goes to the side while shift is held, by itself: the wheel leaves it to that
		float scale = 0.f;   // style::scale when it was begun last
		bool scrollbar = false;

		// the layout's cursor
		t_vec2 cursor, cursor_start, cursor_max, cursor_line_end; // cursor_line_end: right of the last item, at its line's top
		float line_height = 0.f, line_height_last = 0.f;
		float line_text_offset = 0.f, line_text_offset_last = 0.f;
		bool same_line = false;
		float margin = 0.f;  // kept free on the right by what's as wide as there's room, the scrollbar goes in it
		bool in_cell = false, cell_fills = false; // see layout::row(). fills: widgets are as wide as the cell
		t_rect cell;         // where its content goes, scrolled along with it
		bool from_left = false; // begun in a from_left, all of it is
		float about = 0.f;   // and x would be about - x in the ui
	};
	struct t_surface : t_surface_place { t_drawlist drawlist; };
	t_surface* surface();          // the one being filled
	t_rect clip_in_window(const t_surface* surface); // its clip, where that is in the window
	t_surface* find(t_id id);   // a surface by id, null when there's none
	double content_top(const t_surface* surface); // where in the window what's in it begins, exactly however far it's scrolled
	t_surface* begin_surface(t_id id, t_surface::e_kind kind, t_vec2 pos, t_vec2 size, t_vec2 padding, double content = -1.0); // content: how tall what's in it is going to be, when that's known before it's there. otherwise it's as tall as last frame
	void end_surface();
	// what's added up to end_measure() only takes up room, on a surface like the one being filled: nothing is drawn, nothing
	// can be used and nothing is remembered of it. see layout::measure()
	void begin_measure();
	t_vec2 end_measure(); // how big it was
	bool measuring();
	struct t_cell_before { // the surface's layout, end_cell() puts it back
		t_vec2 cursor, cursor_max, cursor_line_end;
		float line_height, line_height_last, line_text_offset, line_text_offset_last;
		bool same_line, in_cell, cell_fills;
		t_rect cell, work;
	};
	t_cell_before begin_cell(const t_rect& cell, bool fills); // content goes in there from here on
	t_vec2 end_cell(const t_cell_before& before);             // how big it was
	void scroll_by(t_surface* surface, float notches); // the mouse wheel, see surfaces.cpp
	float wheel_to_side(const t_rect& bb, t_id id);    // how many of them are for something that goes to the side, positive is to where a line begins. id: its surface's
	float wheel_step(float room);                      // so far one goes in something that's this tall, or this wide for one to the side
	void scrollbar(t_surface* surface);                 // draws it and lets it be dragged, see surfaces.cpp
	void next_to_scrollbar(t_surface* surface);         // it's narrow, a little to the side of it is as good. once everything in the surface is there, that goes first
	void scroll_at_edge();                              // the one under the mouse, while that's close to its top or bottom with something it drags

	// popups open over the window in a stack, a popup opened from inside another one goes over it
	void open_popup(t_id id, bool keyboard = false, bool modal = false); // keyboard: it goes into it, it does anyway when a key pressed what opened it. modal: a click elsewhere doesn't close it
	int popup_count();               // how many are open
	bool pressed_by_keyboard();      // what was pressed this frame was with enter or space
	bool popup_open(t_id id);     // at the level being drawn
	void close_popup();              // the one being drawn and any over it
	void close_popups(int level);    // from that level up
	int modal_level();               // popups under this level can't be used, 0 when none is modal
	int popup_level();               // how many popups are being drawn, 0 outside of them
	t_id popup_opener();             // what the keyboard was on when the one that's open over that level was, 0 without one. a text box whose menu it is
	void begin_popup();              // drawing the popup open at popup_level(), popup_open() has to be true for it
	void end_popup();
}
