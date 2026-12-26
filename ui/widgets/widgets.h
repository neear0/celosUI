#pragma once

// our widgets, built on core (core/core.h)
namespace celosia::widgets {
	// widgets
	bool button(const char* label, const t_vec2& size = t_vec2(0, 0)); // size 0 fits the text, true when it was clicked
	bool checkbox(const char* label, bool* v); // a box with a check mark that eases in and out, true when it was flipped
	bool combo(const char* label, int* current, const char* const items[], int count, int max_items = -1); // a frame opening a popup to pick one of items from, max_items rows before it scrolls (-1 is 8). true when the pick changed
	bool tab_button(const char* label, const t_vec2& size = t_vec2(0, 0)); // render::tabs() lays these out, size 0 is the sidebar's width and the text's height
	bool checkbox_map(const char* label); // checkbox() on variables::config::bools[label]
	void image(const char* name, t_vec2 size = t_vec2(0, 0), float rounding = 0.f); // a resources::images image as an item, size 0 is its own size
	bool color_edit(const char* label, float col[4], bool alpha = true, float saturation_min = 0.f, float value_min = 0.f); // swatch that opens a color picker popup, true when the color changed
	bool color_picker(const char* label, float col[4], bool alpha = true, float saturation_min = 0.f, float value_min = 0.f); // saturation/value square, hue bar and alpha bar. the square only spans saturations and values from the mins up
	bool slider_float(const char* label, float* v, float min, float max, const char* format = "%.1f"); // dragged along a track, true when the value changed. format shows the value
	bool segmented(const char* label, int* current, const char* const items[], int count); // side by side choices in one frame, the picked one in the accent, current -1 picks none. true when one was clicked
	bool swatches(const char* label, float col[4], const t_color* colors, int count); // a row of round color choices, sets col to the clicked one and rings the one col is, true when it changed
	bool toggle(const char* label, bool* v); // an on/off switch, true when it was flipped
	void text(const char* text); // a line of text as an item
	void paragraph(const char* text); // text that wraps to the room there is
	bool icon_button(const char* icon, const char* tooltip = nullptr, float size = 0.f); // a square with a character, "\xE2\x9C\x8E##edit", its frame only shows under the mouse. size 0 is a frame's height
	bool underline_tabs(const char* label, int* current, const char* const items[], int count); // names in a row, a line in the accent slides under the picked one. true when another one was picked
	void progress(const char* label, float amount); // a bar filled from 0 to 1, below 0 it isn't known how far it is and a piece slides along
	void spinner(const char* label, float size = 0.f); // turns while something is worked on, size 0 is a line of text's

	// about the widget before it, shown once the mouse has been on it for a moment or the keyboard is
	void tooltip(const char* text);

	// files from other programs for the widget before it: those that are dropped on it, and those that are pasted while the keyboard is
	// on it. while some are dragged over the window it shows that they can go there. each comes once
	//   widgets::text_area("##message", &message);
	//   for (const widgets::t_file& file : widgets::takes_files()) attach(file);
	struct t_file {
		std::string path; // utf-8. empty for one that isn't on the computer: a picture out of a browser, a screenshot, what came with a mail
		std::string name; // "cat.png"
		std::vector<unsigned char> contents; // of that one
		bool folder = false; // it's one, see t_takes_options::folders
	};
	struct t_takes_options {
		const char* endings = "";   // "png jpg jpeg", all files when it's empty
		const char* text = nullptr; // what it says on the widget meanwhile, dialog::words.drop when it's null
		bool anywhere = false;      // in the whole window, also when the keyboard is on something else that takes no text
		bool folders = false;       // too
	};
	std::vector<t_file> takes_files(const t_takes_options& options = {});

	// a picture out of a file, or one that was dropped or pasted: png, jpeg, gif and bmp. it's read in the background and fades in,
	// photos are the right way up and only take the memory of what shows. size is the room it has at scale 1, a 0 is as much as it
	// needs, below 0 that far from the right or bottom end. see resources::pictures
	//   widgets::picture("holiday.jpg", { 320.f, 240.f });
	enum e_picture {
		picture_fits,   // as large as it goes in there but not larger than it is, and it takes no more room than that
		picture_inside, // the same, in the middle of all of the room
		picture_fills,  // over all of the room, what's longer than it is cut off on both sides
	};
	struct t_picture_options {
		e_picture how = picture_fits;
		bool button = false;        // it can be clicked
		const char* name = nullptr; // what's on it, for who can't see it. otherwise that's the file's name
		float rounding = -1.f;      // of its corners at scale 1, -1 is the theme's
	};
	bool picture(std::string_view path, t_vec2 size = {}, const t_picture_options& options = {}); // utf-8, true when it was clicked
	bool picture(const t_file& file, t_vec2 size = {}, const t_picture_options& options = {});

	// files that go with something, a message or a mail: pictures as small ones, the others by their name and kind, in as many lines as
	// it takes. the index of the one that was clicked, otherwise -1. with a pointer each has a button that takes it out of the list, delete
	// and backspace do that too. label is for screen readers
	//   for (const widgets::t_file& file : widgets::takes_files()) files.push_back(file);
	//   widgets::attachments("Files", &files);
	int attachments(const char* label, const std::vector<t_file>& files);
	int attachments(const char* label, std::vector<t_file>* files);
	// one of them, for a list of your own (layout::flow() puts them into lines) that knows more about it: how much was sent so far
	enum e_attachment { attachment_untouched, attachment_clicked, attachment_removed };
	struct t_attachment_options {
		bool removable = false;      // it has that button
		const char* about = nullptr; // under its name, in place of its kind: "1.2 MB". for a picture it's a tooltip
		float sent = 1.f;            // how much of it was, there's a line for that until it's all. below 0 it isn't known
		bool failed = false;
	};
	e_attachment attachment(const t_file& file, const t_attachment_options& options = {});

	// what a text box could be completed with, right after it: a list under it, or over it when there's no room, while it's typed into. up
	// and down go through it, enter, tab or a click pick. the index of the one picked this frame, otherwise -1. escape hides it until
	// something else is typed. about: more about each of them, shown faintly
	//   const widgets::t_text_result typed = widgets::text_area("##message", &message);
	//   const std::vector<const char*> fitting = commands_like(typed.word);
	//   if (const int i = widgets::suggestions("Commands", fitting.data(), (int)fitting.size()); i >= 0) widgets::complete(fitting[i]);
	int suggestions(const char* label, const char* const items[], int count, int max_items = 8, const char* const about[] = nullptr);

	// a message in the corner of the window for a few seconds, a click takes it away. from any thread, another one's show in the
	// app's first window
	enum e_toast { toast_info, toast_success, toast_warning, toast_error };
	void toast(const char* text, e_toast kind = toast_info, float seconds = 4.f, const char* about = nullptr); // one about the same thing as one that's there takes its place: "Saving" and then "Saved". FLT_MAX seconds stay until they're clicked
	void draw_over(); // tooltips and toasts, core::end_frame() calls it

	// rows of anything, as many as there are: only those that show are built, a list of 100,000 costs the same as one of 20.
	//   widgets::list("Messages", (int)messages.size(), [&](int i) { widgets::text(messages[i].c_str()); });
	// it scrolls with the scroll area or groupbox it's in, what else is in there goes over and under it. rows can be any
	// height and change it, each is its own scope for ids. a row out of view isn't built, so don't count on it running
	struct t_list_options {
		bool follow = false;   // scrolled to the end it stays there when rows are added, like a log or a chat
		float min_width = 0.f; // of one, then there are as many next to each other as fit, like in a layout::grid(). 0 is one in each row
		bool shares = false;   // rows that can be dragged go to other lists too and come from there, see list() in drag.h
	};
	void list(const char* label, int count, void (*row)(void* data, int index), void* data, const t_list_options& options = {});
	template<class T> requires std::is_invocable_v<T&, int>
	void list(const char* label, int count, T&& row, const t_list_options& options = {}) {
		list(label, count, [](void* data, int index) { (*(std::remove_reference_t<T>*)data)(index); }, (void*)std::addressof(row), options);
	}

	// a row that opens and closes what's under it, which only runs while some of it shows. true when a click did either
	//   widgets::fold("Advanced", [&] { widgets::slider_float("Softness", &softness, 0.f, 1.f); });
	// with a state it's for what a longer job does, one for each step. one without a function doesn't open
	//   widgets::fold("Ran the tests", { .state = widgets::fold_done, .about = "ctest", .value = "12 s" }, [&] { widgets::code("##output", output); });
	enum e_fold { fold_plain, fold_busy, fold_done, fold_failed }; // what's in front of it: nothing, a spinner, a check mark, a cross
	struct t_fold_options {
		e_fold state = fold_plain;
		const char* icon = nullptr;  // in place of the check mark
		const char* about = nullptr; // after what it's called, fainter: a file, a command. its first line, as much of it as there's room for
		const char* value = nullptr; // at its end: how long it took
		bool open = false;           // what it starts as
		bool* is_open = nullptr;     // for an app that wants to know, or opens and closes it too. otherwise it's remembered here
	};
	bool fold(const char* label, const t_fold_options& options, const layout::t_cell* content = nullptr);
	template<class T> requires std::is_invocable_v<T&>
	bool fold(const char* label, const t_fold_options& options, T&& content) {
		const layout::t_cell in = layout::cell(content);
		return fold(label, options, &in);
	}
	template<class T> requires std::is_invocable_v<T&>
	bool fold(const char* label, T&& content) { return fold(label, t_fold_options(), content); }

	// a card around what's in it, as tall as that is. for one that isn't wider either, a message in a chat, put it in a layout::fit()
	//   widgets::card([&] { widgets::paragraph(message.c_str()); });
	void card(const layout::t_cell& content);
	template<class T> requires std::is_invocable_v<T&>
	void card(T&& content) { card(static_cast<const layout::t_cell&>(layout::cell(content))); }

	// a question that has to be answered before something goes on, like whether a file may be changed: a card with what it's
	// about and the answers under it, the first one stands out. which one was picked this frame, otherwise -1. it can't be answered right
	// when it comes up (t_look::ask.wait), by a click that was meant for something else
	//   const int answer = widgets::ask("Change shapes.cpp?", { "Allow", "Always allow", "Deny" }, [&] { widgets::diff("shapes.cpp", before, after); });
	int ask(const char* label, const char* const answers[], int count, const layout::t_cell* content = nullptr);
	inline int ask(const char* label, std::initializer_list<const char*> answers) { return ask(label, answers.begin(), (int)answers.size()); }
	template<class T> requires std::is_invocable_v<T&>
	int ask(const char* label, std::initializer_list<const char*> answers, T&& content) {
		const layout::t_cell in = layout::cell(content);
		return ask(label, answers.begin(), (int)answers.size(), &in);
	}

	// a text written in markdown: headings, bold, italic and struck text, lists, tasks, quotes, tables, code, links and pictures,
	// see markdown/markdown.h. as wide as the room there is, in the theme's colors (t_look::markdown) and fonts. it's selected
	// with the mouse and copied with ctrl+c. a picture's address is the name of a resources::images image, or a file's
	//   widgets::markdown("answer", answer, { .growing = busy });
	// it's read and laid out once, a text that got longer goes on where it was: one that comes in letter by letter costs as much
	// as its last lines, however long it is by then
	struct t_markdown_options {
		bool growing = false;    // more of it is coming: what's only begun at its end looks finished already
		bool opens_links = true; // to the web or a mail, in the user's browser. "#heading" goes there in any case
		resources::pictures::t_in pictures = {}; // resources::pictures::in(folder): those that aren't an image are files in there
	};
	std::string_view markdown(const char* label, std::string_view text, const t_markdown_options& options = {}); // the address of the link that was clicked, mostly empty
	std::string selected_text(); // what's selected in one of them, or in one of these:

	// code on its own, its words in the theme's colors (t_look::code). what's written in is found by its name, see code/code.h
	//   widgets::code("main.cpp", text, { .numbers = true });
	struct t_code_options {
		const char* language = nullptr; // "cpp" or "python", or what its files end with. without it the label says it, when that's the name of a file
		bool numbers = false;           // before the lines
		int first = 1;                  // of the first one
		int max_lines = 0;              // no more than that many show until a click on the row after them, 0 is all
		int marked = 0;                 // the number of a line that stands out in red, one with a mistake
	};
	void code(const char* label, std::string_view text, const t_code_options& options = {});

	// what changed between two texts: the lines that are gone and the ones that are new, with the words in them that are others. those that
	// didn't change are hidden but for a few around each change, a click shows them
	//   widgets::diff("src/main.cpp", before, after);
	struct t_diff_options {
		const char* language = nullptr; // like code()'s
		int around = 3;                 // so many lines that didn't change show around one that did, -1 shows all
		bool numbers = true;
		bool growing = false;           // more of the second text is coming. what isn't in it yet isn't gone
		int max_lines = 0;              // like code()'s
	};
	void diff(const char* label, std::string_view before, std::string_view after, const t_diff_options& options = {});
	struct t_patch_options {
		bool numbers = true;
		int max_lines = 0; // of each file
	};
	void patch(const char* label, std::string_view patch, const t_patch_options& options = {}); // the same for one that's there already, from git diff for example. each file in it has a card

	// text the user types. the text is the app's, utf-8, and can be changed by the app at any time.
	//   if (widgets::text_box("Search", &query, { .hint = "Name or tag" })) search(query);
	// all options are optional and in any scope: ctrl+arrows go by words, a double click picks a word and a triple one a line,
	// ctrl+a, c, x, v, z and y do what they do elsewhere
	struct t_text_options {
		const char* hint = nullptr;  // shown faintly while there's no text
		bool password = false;       // shown as dots, and can't be copied
		bool read_only = false;      // can be selected and copied
		int max_length = 0;          // in characters, 0 for as many as fit in memory
		bool (*allow)(unsigned int character) = nullptr; // false leaves a typed or pasted character out
		bool enter_submits = false;  // text_area(): enter submits and shift+enter starts a line, otherwise ctrl+enter submits
		int max_lines = 0;           // text_area(): it gets taller with its text up to that many, and only scrolls then. 0 is always the same
		float width = 0.f;           // like a button's, 0 is as wide as a combo
	};
	struct t_text_result {
		bool changed = false;
		bool submitted = false; // enter was pressed
		std::string_view word;  // while it's typed into: what's before the cursor up to a space, like "/he" or "@file". a part of the text, so only good until that changes. see suggestions()
		operator bool() const { return changed; }
	};
	t_text_result text_box(const char* label, std::string* text, const t_text_options& options = {});              // one line
	t_text_result text_area(const char* label, std::string* text, int lines = 4, const t_text_options& options = {}); // wraps to its width and scrolls when there's more than its lines. 0 is as many as there's room for
	bool number(const char* label, float* v, float min = -FLT_MAX, float max = FLT_MAX, float step = 1.f, const char* format = "%g"); // typed, or stepped with the up and down arrows, ten steps with shift. true when it changed: on enter or once the keyboard leaves, escape drops what was typed
	bool number(const char* label, int* v, int min = INT_MIN, int max = INT_MAX, int step = 1);

	// keys that the user picks by pressing them, for input::shortcut() or platform::hotkey(). backspace is for none. keys are empty then, and
	// otherwise the way they're written there: "Ctrl+Alt+K". true when they changed
	//   if (widgets::shortcut("Show the window", &keys)) save();
	struct t_shortcut_options {
		bool plain = false; // also a letter on its own, or with shift. for the ones that only work in the app's window
		float width = 0.f;  // like a text box's
	};
	bool shortcut(const char* label, std::string* keys, const t_shortcut_options& options = {});

	// types into a text box for the user, its next frame has it: an emoji, a quote, what was said. it goes where the cursor is, in place
	// of what's selected, and ctrl+z takes it back
	//   if (widgets::icon_button(smile)) { widgets::type(message, smile); core::edit(message); } // message = core::id("##message")
	void type(t_id text_box, std::string_view text);
	void complete(std::string_view with, bool space = true); // the word before the cursor (t_text_result::word) in the one that's typed into, with a space after it

	// a right click on a text box, or the menu key, opens a menu with undo, cut, copy, paste and the like. one of the app's own takes its
	// place, and can have the same in it. so can an "Edit" menu of the app, it's about the text box that was typed into last
	//   widgets::text_area("Notes", &notes);
	//   if (menu::context()) {
	//       widgets::text_items();
	//       menu::separator();
	//       if (menu::item("Insert the date")) widgets::type(core::id("Notes"), today());
	//       menu::end();
	//   }
	void text_items();
	inline struct t_text_words { // what's in it, for apps in another language
		const char* undo = "Undo", * redo = "Redo", * cut = "Cut", * copy = "Copy", * paste = "Paste", * remove = "Delete", * select_all = "Select all";
		const char* copy_link = "Copy the link"; // of one in a markdown() that was clicked, its menu has that, copy and select all
	} text_words;

	// widgets can't be used and are faded (t_look::disabled) up to the end of the scope:
	//   widgets::disabled off(!connected);
	struct disabled {
		disabled(bool when = true);
		~disabled();
		disabled(const disabled&) = delete;
		bool before;
		float opacity_before;
	};

	// what there is to draw of a widget, for an app that draws its own (style::drawing). where it is, the mouse, the keyboard
	// and the value are taken care of already
	struct t_item {
		t_drawlist* drawlist = nullptr;
		t_id id = 0;       // for animations::key() of its own
		const char* label = nullptr; // up to render::text::label_end()
		t_rect rect;         // all of the item, with its label
		t_rect frame;        // the part without the label: a checkbox's box, a slider's track from its lowest value to its highest
		float hovered = 0.f, held = 0.f; // 0 to 1, eased
		float amount = 0.f;  // 0 to 1. how far a toggle or checkbox is on, a tab is active or a combo is open, eased. where a slider is, as it is
		const char* value = nullptr; // a slider's text, a combo's picked item, null when there's none
		bool focused = false, disabled = false; // the keyboard is on it, it can't be used. fade what isn't drawn with a t_tone by style::opacity
	};
	t_item item(t_id id, const char* label, const t_rect& rect, const t_rect& frame, bool hovered, bool held); // fills one in, for widgets of your own as well

	// a widget of your own. custom() takes care of its place, label, mouse, keyboard and what screen readers and tests are told,
	// what's left is drawing it:
	//   bool lamp(const char* label, bool* on) {
	//       widgets::t_custom w = widgets::custom(label, { .size = { 24.f, 24.f }, .role = accessibility::e_role::toggle, .about = { .state = *on ? accessibility::state_on : 0u } });
	//       if (w.pressed) *on = !*on;
	//       if (w.visible) w.drawlist->fill_circle(w.frame.center(), 10.f * style::scale, w.ease("light", *on ? style::tones::accent : style::tones::idle));
	//       return w.pressed;
	//   }
	struct t_custom_options {
		t_vec2 size;          // at scale 1, without the label. 0 is as wide as a combo and as tall as a button, below 0 that far from the right or bottom end of the room there is
		accessibility::e_role role = accessibility::e_role::button;
		accessibility::t_about about; // its value and state. slide() goes from its min to its max
		bool label = true;       // to the right of it. false: it shows it itself, or not at all
		bool shows_only = false; // can't be used, the mouse and the keyboard pass over it
		int flags = core::item_none; // core::e_item_flags. item_moves when it looks at mouse() by itself while it's held, slide() says so already
	};
	enum e_slide { slide_right, slide_up, slide_turn }; // where the mouse is, or for a knob how far it's pulled up or down
	struct t_custom : t_item {
		bool visible = false; // there's nothing to draw when it isn't
		bool pressed = false; // a click, or enter or space
		float min = 0.f, max = 0.f, step = 0.f;

		float ease(const char* name, float goal, float speed = 0.f) const; // towards goal, a bit more every frame. name tells what this widget eases apart
		t_color ease(const char* name, const style::t_tone& goal) const;
		t_color ease(const char* name, style::tones::t_role goal) const { return ease(name, style::t_tone(goal)); }
		t_vec2 mouse() const;    // where it is on the frame, 0 to 1 from the top left
		bool slide(float* v, e_slide how = slide_right); // the mouse, the arrow keys and screen readers change v. true when one did
	};
	t_custom custom(const char* label, const t_custom_options& options = {});

	// drawing
	void add_rect_filled_half_rounded(t_drawlist* drawlist, const t_vec2& min, const t_vec2& max, const t_color& clr, float rounding);

	// item frames, functions/. id is the item's, the animated ones ease their color per item
	void render_frame_border_color(t_vec2 p_min, t_vec2 p_max, t_color clr, float rounding = 0.0f);
	void render_frame_border_animated(t_id id, t_vec2 p_min, t_vec2 p_max, t_color fill_col, float rounding = 0.0f);
	void render_frame_animated(t_id id, t_vec2 p_min, t_vec2 p_max, t_color fill_col, float rounding = 0.0f);
}

// functions that draw a widget in place of CelosUI, null keeps its look. for all of a kind, or for a scope:
//   style::drawing::button = [](const widgets::t_item& item) { ... };
//   style::scoped mine(style::drawing::toggle, draw_my_toggle);
namespace celosia::style::drawing {
	using t_draw = void (*)(const widgets::t_item& item);
	inline t_draw button = nullptr;
	inline t_draw tab = nullptr;
	inline t_draw checkbox = nullptr;
	inline t_draw toggle = nullptr;
	inline t_draw slider = nullptr;
	inline t_draw combo = nullptr; // not its popup
}

// the surfaces widgets go on, core's surfaces (core/surfaces.cpp)
namespace celosia::window {
	void begin(const char* name, t_vec2 pos, t_vec2 size); // the window the ui fills: no title bar, can't be moved or resized by itself
	void end();
}
namespace celosia::scroll_area {
	void begin(t_id id, t_vec2 size); // a region at the cursor that scrolls smoothly when its content doesn't fit
	void begin(const char* name, t_vec2 size);
	void end();
}
namespace celosia::popup {
	void open(t_id id);
	bool is_open(t_id id);
	// while popup id is open: a frosted window over the ui under anchor (above it when there's no room below), padding
	// inside it, at least min_width wide and at most max_height tall, sized to what's in it. end() only when it returns true
	bool begin(t_id id, const t_rect& anchor, t_vec2 padding, float min_width = 0.f, float max_height = FLT_MAX);
	void end();
	void close_current(); // the popup being drawn, e.g. once one of its items was picked

	// for popups of your own
	bool begin_centered(t_id id, t_vec2 padding, float width); // in the middle of the window, as tall as what's in it
	core::t_surface* begin_floating(t_id id, t_vec2 pos, t_vec2 size, t_vec2 padding, bool under_mouse); // not one that opens and closes, there while it's begun. core::end_surface() ends it
	t_vec2 place(const t_rect& anchor, t_vec2 size); // where popup::begin() would put one
	void glass(core::t_surface* surface); // its background
	void border(core::t_surface* surface); // the line around it when the theme has one, core::end_surface() draws it over what's in it
}

// menus, opened by a widget or by a right click on one:
//   if (widgets::button("File")) menu::open("file");
//   if (menu::begin("file")) {                 // under the widget before it, menu::context("file") is where it was right-clicked
//       if (menu::item("Save", "Ctrl+S")) save();
//       if (menu::sub("Recent")) { ...; menu::end(); }
//       menu::end();
//   }
namespace celosia::menu {
	void open(const char* label);
	bool begin(const char* label);
	bool context(const char* label = "##context");
	bool built_in(t_id id, const char* label); // the same for a widget that has a menu by itself, called at its end. a context() after the widget takes its place
	bool item(const char* label, const char* shortcut = nullptr, bool checked = false, bool enabled = true); // true when it was picked, which closes the menus. shortcut is only shown
	bool sub(const char* label); // another menu next to it, opened by the mouse being on it, a click or the right arrow
	void separator();
	void end(); // for each that returned true

	// a menu that the system shows, see platform::tray(). item() and the others write down what's in it while there's one of these
	struct t_entry {
		std::string label, shortcut;
		t_id id = 0;
		int level = 0;      // how many it's inside of
		bool checked = false, enabled = true;
		bool line = false;  // a separator
		bool opens = false; // the ones after it that are a level deeper are in it
	};
	struct t_outside {
		std::vector<t_entry>* entries = nullptr; // null only finds out whether they're the same as before
		t_id picked = 0; // that one says that it was
		t_id all = 0;    // a number for everything in it
		int level = 0, lines = 0;
		t_id inside[8] = {};
	};
	inline t_outside* outside = nullptr;
}

// a window in the middle that has to be answered, the ones under it can't be used until then. open() and begin() go by the
// title, from anywhere, also from inside a menu. escape closes it
//   if (widgets::button("Delete")) dialog::open("Delete the file?");
//   if (dialog::confirm("Delete the file?", "There's no way back.", "Delete")) remove(file);
namespace celosia::dialog {
	void open(const char* title);
	bool begin(const char* title, float width = 360.f); // width at scale 1
	void close(); // the one being drawn
	void end();
	bool confirm(const char* title, const char* text, const char* yes = "OK", const char* no = "Cancel"); // all of one with two buttons, true when it's answered with yes
}
