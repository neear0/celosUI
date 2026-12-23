#pragma once

// our widgets, built on core (core/core.h)
namespace celosia::widgets {
	// widgets
	bool button(const char* label, const ImVec2& size = ImVec2(0, 0)); // size 0 fits the text, true when it was clicked
	bool checkbox(const char* label, bool* v); // a box with a check mark that eases in and out, true when it was flipped
	bool combo(const char* label, int* current, const char* const items[], int count, int max_items = -1); // a frame opening a popup to pick one of items from, max_items rows before it scrolls (-1 is 8). true when the pick changed
	bool tab_button(const char* label, const ImVec2& size = ImVec2(0, 0)); // render::tabs() lays these out, size 0 is the sidebar's width and the text's height
	bool checkbox_map(const char* label); // checkbox() on variables::config::bools[label]
	void image(const char* name, ImVec2 size = ImVec2(0, 0), float rounding = 0.f); // a resources::images image as an item, size 0 is its own size
	bool color_edit(const char* label, float col[4], bool alpha = true, float saturation_min = 0.f, float value_min = 0.f); // swatch that opens a color picker popup, true when the color changed
	bool color_picker(const char* label, float col[4], bool alpha = true, float saturation_min = 0.f, float value_min = 0.f); // saturation/value square, hue bar and alpha bar. the square only spans saturations and values from the mins up
	bool slider_float(const char* label, float* v, float min, float max, const char* format = "%.1f"); // dragged along a track, true when the value changed. format shows the value
	bool segmented(const char* label, int* current, const char* const items[], int count); // side by side choices in one frame, the picked one in the accent, current -1 picks none. true when one was clicked
	bool swatches(const char* label, float col[4], const ImColor* colors, int count); // a row of round color choices, sets col to the clicked one and rings the one col is, true when it changed
	bool toggle(const char* label, bool* v); // an on/off switch, true when it was flipped
	void text(const char* text); // a line of text as an item

	// rows of anything, as many as there are: only those that show are built, a list of 100,000 costs the same as one of 20.
	//   widgets::list("Messages", (int)messages.size(), [&](int i) { widgets::text(messages[i].c_str()); });
	// it scrolls with the scroll area or groupbox it's in, what else is in there goes over and under it. rows can be any
	// height and change it, each is its own scope for ids. a row out of view isn't built, so don't count on it running
	struct t_list_options {
		bool follow = false; // scrolled to the end it stays there when rows are added, like a log or a chat
	};
	void list(const char* label, int count, void (*row)(void* data, int index), void* data, const t_list_options& options = {});
	template<class T> requires std::is_invocable_v<T&, int>
	void list(const char* label, int count, T&& row, const t_list_options& options = {}) {
		list(label, count, [](void* data, int index) { (*(std::remove_reference_t<T>*)data)(index); }, (void*)std::addressof(row), options);
	}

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
		float width = 0.f;           // like a button's, 0 is as wide as a combo
	};
	struct t_text_result {
		bool changed = false;
		bool submitted = false; // enter was pressed
		operator bool() const { return changed; }
	};
	t_text_result text_box(const char* label, std::string* text, const t_text_options& options = {});              // one line
	t_text_result text_area(const char* label, std::string* text, int lines = 4, const t_text_options& options = {}); // wraps to its width and scrolls when there's more than its lines
	bool number(const char* label, float* v, float min = -FLT_MAX, float max = FLT_MAX, float step = 1.f, const char* format = "%g"); // typed, or stepped with the up and down arrows, ten steps with shift. true when it changed: on enter or once the keyboard leaves, escape drops what was typed
	bool number(const char* label, int* v, int min = INT_MIN, int max = INT_MAX, int step = 1);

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
		ImDrawList* drawlist;
		ImGuiID id;          // for animations::key() of its own
		const char* label;   // up to render::text::label_end()
		ImRect rect;         // all of the item, with its label
		ImRect frame;        // the part without the label: a checkbox's box, a slider's track from its lowest value to its highest
		float hovered, held; // 0 to 1, eased
		float amount = 0.f;  // 0 to 1. how far a toggle or checkbox is on, a tab is active or a combo is open, eased. where a slider is, as it is
		const char* value = nullptr; // a slider's text, a combo's picked item, null when there's none
		bool focused, disabled;      // the keyboard is on it, it can't be used. fade what isn't drawn with a t_tone by style::opacity
	};
	t_item item(ImGuiID id, const char* label, const ImRect& rect, const ImRect& frame, bool hovered, bool held); // fills one in, for widgets of your own as well

	// drawing
	void add_rect_filled_half_rounded(ImDrawList* drawlist, const ImVec2& min, const ImVec2& max, const ImColor& clr, float rounding);

	// item frames, functions/. id is the item's, the animated ones ease their color per item
	void render_frame_border_color(ImVec2 p_min, ImVec2 p_max, ImColor clr, float rounding = 0.0f);
	void render_frame_border_animated(ImGuiID id, ImVec2 p_min, ImVec2 p_max, ImColor fill_col, float rounding = 0.0f);
	void render_frame_animated(ImGuiID id, ImVec2 p_min, ImVec2 p_max, ImColor fill_col, float rounding = 0.0f);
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
	void begin(const char* name, ImVec2 pos, ImVec2 size); // the window the ui fills: no title bar, can't be moved or resized by itself
	void end();
}
namespace celosia::scroll_area {
	void begin(ImGuiID id, ImVec2 size); // a region at the cursor that scrolls smoothly when its content doesn't fit
	void begin(const char* name, ImVec2 size);
	void end();
}
namespace celosia::popup {
	void open(ImGuiID id);
	bool is_open(ImGuiID id);
	// while popup id is open: a frosted window over the ui under anchor (above it when there's no room below), padding
	// inside it, at least min_width wide and at most max_height tall, sized to what's in it. end() only when it returns true
	bool begin(ImGuiID id, const ImRect& anchor, ImVec2 padding, float min_width = 0.f, float max_height = FLT_MAX);
	void end();
	void close_current(); // the popup being drawn, e.g. once one of its items was picked
}
