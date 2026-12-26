#pragma once

namespace celosia::effects { struct t_fill; }

namespace celosia::render {
	struct t_tab_content { // what the open tab drew this frame, the tab switch fades it out and in
		t_drawlist* drawlist = nullptr; // the window's, from vtx_begin to vtx_end: the groupbox panels and titles
		int vtx_begin = 0, vtx_end = 0;
		std::vector<t_drawlist*> children; // the groupboxes' child windows, all of them
	};
	inline t_tab_content tab_content; // cleared every frame, filled by begin_tab_content() and groupbox::begin()
	void begin_tab_content(); // what's drawn from here to end_tab_content() is the open tab, ui::tab_current
	void end_tab_content();

	void background(); // of the whole window, call it first: style::fills::window, or what style::window::background says, and the film grain
	void titlebar(); // variables::title across the top of the window, style::titlebar::height tall
	void panel(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color color, float rounding); // glass with the shader background, a flat fill otherwise

	// one of the theme's (style::themes::t_icons), as tall as a line of that size. false when it's empty, a shape goes there then.
	// sideways: it points to the side, in a ui from the right that's the other one
	bool icon(t_drawlist* drawlist, const std::string& icon, t_vec2 center, float size, t_rgba color, bool sideways = false);

	// what's drawn where a theme has no icon
	void arrow(t_drawlist* drawlist, t_vec2 center, float radius, t_rgba color, bool sideways = false); // down, or to the right
	void check_mark(t_drawlist* drawlist, t_vec2 pos, float size, t_rgba color); // pos is its upper left corner
	void cross(t_drawlist* drawlist, t_vec2 center, float size, t_rgba color);
	void page(t_drawlist* drawlist, t_vec2 center, float size, t_rgba color); // for a file. as tall as a line of that size, like folder()
	void folder(t_drawlist* drawlist, t_vec2 center, float size, t_rgba color);
	void spinner(t_drawlist* drawlist, t_vec2 center, float across, float alpha = 1.f); // widgets::spinner()'s
	// where something that's dragged can go, over what's there: an outline, and a fill with the text while the mouse is over it. or a line
	// between two widgets. id: they fade in and out, so they're called for a while longer
	void drop_place(t_id id, const t_rect& rect, const char* text, bool fits, bool over);
	void drop_outline(t_id id, const t_rect& rect); // once more, over what's dragged there and hides it
	void drop_line(t_id id, const t_rect& where, bool upright, bool shows); // through its middle
	void checkered(t_drawlist* drawlist, const t_rect& rect, t_rgba color, float cell, float rounding = 0.f); // color over a checkerboard, which shows how see-through it is

	// text in any draw list, font nullptr is the current font. text_end nullptr goes to the end of the string, a label's
	// shown part ends at label_end(), what's after "##" only makes its id
	namespace text {
		const char* label_end(const char* label);
		t_vec2 size(const char* text, const char* text_end = nullptr, t_typeface* font = nullptr); // width rounded up to whole pixels
		void draw(t_drawlist* drawlist, t_vec2 pos, t_rgba color, const char* text, const char* text_end = nullptr, t_typeface* font = nullptr);
		// a shader in place of the color, spread over the room the text takes. draw(core::drawlist(), pos, shaders::aurora{}, "Hello")
		void draw(t_drawlist* drawlist, t_vec2 pos, const effects::t_fill& fill, const char* text, const char* text_end = nullptr, t_typeface* font = nullptr);
		// in the current font, placed in min..max by align (0 left/top, 1 right/bottom) and cut off at clip (min..max when nullptr)
		void draw_aligned(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_vec2 align, t_rgba color, const char* text, const char* text_end = nullptr, const t_vec2* known_size = nullptr, const t_rect* clip = nullptr);
		// what of it there's room for, with ... where the rest was, only its first line. keep_end: that's at its start, for the path of a file. good until the next call
		std::string_view fitting(std::string_view text, float room, t_typeface* font = nullptr, bool keep_end = false);
	}

	enum class e_tabs_layout { vertical, horizontal };
	// tab buttons that place and size themselves in the space left in the window: one under the other at full width, or side by side
	// sharing the width. returns the index of the active tab, the first one starts active when none is
	int tabs(std::initializer_list<const char*> labels, e_tabs_layout layout = e_tabs_layout::vertical);

	namespace groupbox {
		enum e_group_layout { fullscreen, two, four };
		inline t_rect room;   // what the groupboxes share, the whole window until area() is called
		inline int index = 0; // position of the next groupbox, area() starts over
		void area(const t_rect& room); // the groupboxes after this go in room, with style::frame::size_padding around them
		float title_height(const char* description = ""); // of the title at the top, grows when the text needs it
		void body(t_drawlist* drawlist, const t_vec2 offset, const t_vec2 offset_max, const char* title = "", const char* description = "");
		// layout: fullscreen fills the area, two stack in it, four make a 2x2 grid. groupbox::index picks the cell
		void begin(const char* title, const char* description = "", e_group_layout layout = e_group_layout::two);
		void end();
	}
}