#pragma once
#include <optional>
#include "tokens.h"

namespace celosia::style {
	// how big the ui is drawn, 1 at 96 dpi. platform::create() sets it from the monitor the window opens on and set_scale()
	// scales the sizes in here along, they're in pixels at scale 1 until then
	inline float scale = 1.f;

	namespace general {
		inline t_color main_color = { 189, 122, 255,255 }; // the one the user picks
		inline t_color accent = main_color; // main_color as it's drawn: lighter or darker where the theme needs it to stand out, apply() works it out
		inline int rounding = 4;
		inline int rounding_window = 0;
		inline int rounding_popup = 0;
		inline float scroll_speed = 15.f;
		inline float scroll_multiplier = 2.f;
		inline float scroll_friction = 4.f; // what's pushed on a touchpad goes on once the fingers are lifted, and loses that share of its speed a second. with a large one it stops right away
		inline t_vec2 padding = {10, 10};
		inline t_vec2 spacing = {0, 4}; // between items
		inline t_vec2 inner_spacing = {4, 4}; // inside an item, e.g. between a frame and its label
		inline float popup_margin = 3.f; // kept between a popup and the window's edges
	}
	namespace scrollbar {
		inline float width = 4.f;
		inline float rounding = 9.f;  // of the grab
		inline float grab_min = 12.f; // the shortest the grab gets
	}
	namespace window {
		enum e_background { blur, shader };
		inline e_background background = blur; // blur: the os blurs the desktop behind the window (windows, kwin on x11), shader: effects::background with glass panels
		inline float noise = 0.04f; // film grain (effects::noise) over the background and panels, how strong it is, 0 turns it off
		inline float glass_blur = 12.f; // radius in pixels of the frosted glass (effects::blur): the popups, and the panels over the shader background
		inline float glass_opacity = 0.4f; // with the blur background: how much the window's background and panels cover the blurred desktop, see glass_cover()
		float glass_cover(); // glass_opacity from the active theme's glass_floor up to 1, what the window's background and panels are multiplied by
		float glass_alpha(float alpha); // of something see-through, more opaque the less glass there is in the active theme, see t_look::effects
		inline float resize_edge = 6.f; // how close to the window's edge the mouse resizes it, at scale 1. see platform::resizable
		float rounding(); // of its corners: general::rounding_window, none while it's maximized or full screen
		t_color background_color(); // the active theme's background as the window draws it, see-through by glass_cover() over the os blur
	}
	namespace layout { // see layout::row()
		inline float gap = 8.f;    // between the cells
		inline float align = 0.5f; // of the cells in a row that aren't as tall as the tallest: 0 top, 0.5 middle, 1 bottom
	}
	// how far the values above that a user can change may go: far enough to make the window their own, not so far it falls
	// apart. keep_in_limits() holds them to these whatever set them, the demo's sliders and color picker only reach this far
	namespace limits {
		inline float saturation_min = 0.3f; // of the main color, greyer and the accent no longer stands out from the theme
		inline float value_min = 0.5f; // of the main color, darker and the groupbox titles, the checkmarks and the logo disappear
		inline float glass_blur_min = 6.f; // in pixels at scale 1, less and the glass is only a tint with what's behind it sharp
		inline float glass_blur_max = 32.f;
		inline float glass_opacity_min = 0.3f; // less and the text is lost against a bright desktop, or a dark one with the light theme
		inline float noise_max = 0.1f;
		inline float accent_contrast_min = 3.f; // between the accent and the theme's background, the least for parts of a ui to be told apart
	}
	// ready made choices for the values above, all inside limits: what a user picks from first, the sliders and the
	// color picker are there for going further
	namespace presets {
		inline t_color accents[] = {
			{ 189, 122, 255, 255 }, // violet, the default
			{ 92, 140, 255, 255 },  // blue
			{ 38, 198, 180, 255 },  // teal
			{ 110, 200, 90, 255 },  // green
			{ 255, 176, 64, 255 },  // amber
			{ 255, 96, 96, 255 },   // coral
			{ 255, 110, 190, 255 }, // pink
		};
		struct t_glass {
			const char* name;
			float blur;    // window::glass_blur in pixels at scale 1
			float opacity; // window::glass_opacity
		};
		inline t_glass glass[] = { { "Clear", 6.f, 0.3f }, { "Frosted", 12.f, 0.4f }, { "Solid", 24.f, 0.85f } };
		void set_glass(const t_glass& preset);
		int glass_current(); // the glass preset the window is set to, -1 once the sliders moved it off them all
		inline float noise = 0.04f; // window::noise when the film grain is on
	}
	namespace titlebar {
		inline float height = 45;
		inline float button_size = 30;
		inline bool buttons = false; // minimize, maximize (when platform::resizable is on) and close on the right, set by the app
		inline int padding = 2;
	}
	namespace sidebar {
		inline float width = 165;
	}
	namespace frame {
		inline t_vec2 size_padding = {10,10};
		inline float border_size = 2.f;

		inline float tab_switch_animation_max = 16; // how far the groupboxes move down while the tab switches
		inline float tab_switch_out = 0.12f; // seconds the old tab takes to fade out
		inline float tab_switch_in = 0.3f; // seconds the new tab takes to fade in
	}
	namespace groupbox {
		inline float height = 40; // of the title, the least it can be, see render::groupbox::title_height()
		inline int padding = titlebar::padding * 4;
		enum e_title_style { full, minimal }; // full: a gradient bar, minimal: a plain bar with a gradient underline
		inline e_title_style title_style = full; // not part of a theme, switching the theme keeps it
	}

	namespace themes {
		// sizes shared by all widgets, in pixels at scale 1. set() puts them into general, frame and the like above, those that are
		// different from the last theme's: what an app sets there itself stays when the theme has nothing to say about it
		struct t_sizes {
			float rounding = 4.f, rounding_window = 0.f, rounding_popup = 0.f;
			float padding_x = 10.f, padding_y = 10.f;
			float spacing_x = 0.f, spacing_y = 4.f;             // between items
			float inner_spacing_x = 4.f, inner_spacing_y = 4.f; // inside an item, e.g. between a frame and its label
			float frame_padding_x = 10.f, frame_padding_y = 10.f; // inside buttons and the like, it makes them as tall as they are
			float border = 2.f;
			float scrollbar = 4.f;
			float gap = 8.f;       // between the cells of layout::row()
			float titlebar = 45.f, sidebar = 165.f, groupbox_title = 40.f;
		};
		struct t_font { // one of resources::fonts by its name, size 0 is its own
			std::string name;
			float size = 0.f;
			t_typeface* get() const;
		};
		struct t_fonts {
			t_font text = { "default" };
			t_font small_text = { "default_smaller" }; // a groupbox's description
			t_font title = { "title" };                // the titlebar's and a dialog's
			t_font icons = { "default" };
			// in a text, see widgets::markdown(). size 0 is as large as what's around it, or t_look::t_markdown::code_size of that
			t_font bold = { "bold" };
			t_font italic = { "italic" };
			t_font bold_italic = { "bold_italic" };
			t_font code = { "mono" };
		};
		struct t_icons { // characters of fonts.icons, or the fallback fonts. empty ones are drawn as shapes
			std::string check;       // in a checkbox and a menu
			std::string down, right; // a combo's arrow, a sub menu's
			std::string minimize, maximize, restore, close;
			std::string folder, file;
		};
		// shaders in place of the colors the widgets fill themselves with: theme.fills.button = shaders::aurora{}. set() puts them into
		// style::fills. what the app has there itself stays where the theme says nothing, an empty effects::t_fill says that there's none
		struct t_fills {
			std::optional<effects::t_fill> window, panel, popup, title, button, tab, frame, accent;
		};
		inline constexpr struct { const char* name; std::optional<effects::t_fill> t_fills::* at; effects::t_fill* used; } all_fills[] = {
			{ "fill.window", &t_fills::window, &fills::window }, { "fill.panel", &t_fills::panel, &fills::panel }, { "fill.popup", &t_fills::popup, &fills::popup }, { "fill.title", &t_fills::title, &fills::title },
			{ "fill.button", &t_fills::button, &fills::button }, { "fill.tab", &t_fills::tab, &fills::tab }, { "fill.frame", &t_fills::frame, &fills::frame }, { "fill.accent", &t_fills::accent, &fills::accent },
		};

		// a whole look: copy one, change it and give it to set(). the palette is here, what each widget makes of it is in t_look
		struct t_theme : t_look {
			std::string name;

			t_color background;
			t_color background_darker;

			t_color frame_border;
			t_color frame_fill;

			t_color idle;
			t_color held;
			t_color hovered;
			t_color active;

			t_color text;

			t_color accent = t_color(0, 0, 0, 0); // set() makes it the main color, see-through leaves the one the user picked
			t_sizes sizes;
			t_fonts fonts;
			t_icons icons;
			t_fills fills;

			float glass_floor = 0.f; // with the blur background: the least window::glass_cover() goes, a light theme over a dark desktop is grey otherwise
		};
		void swap(t_theme& a, t_theme& b); // for ui::t_kept, std::swap makes a third one with all of its texts

		inline t_theme dark;
		inline t_theme light;
		inline t_theme graphite; // flat, with none of the effects

		inline t_theme active;

		void initialize();
		inline float lerp_speed = 8.f; // how fast set() eases into a new theme
		void set(const t_theme& theme, bool instant = false); // eases active into theme, or switches at once
		const t_theme& chosen(); // what set() was given last, active may still be on its way there
		void try_out(const std::function<void()>& f); // what f sets is only for as long as it takes. for tools::open()
		inline int version = 0;  // counts up with every set()
		void update(); // eases active a step towards the theme given to set() and applies it, ui::begin() calls it every frame

		// as text, a value a line, see "Themes in files" in the README. when something in it is wrong the theme stays as it is and
		// error says which line. what isn't in it stays as it was in theme
		bool read(t_theme& theme, std::string_view text, std::string* error = nullptr);
		std::string write(const t_theme& theme, const t_theme& base = dark); // what's different from base
		bool load(const std::string& path, t_theme& theme, std::string* error = nullptr); // paths are utf-8
		bool save(const std::string& path, const t_theme& theme, const t_theme& base = dark);
		bool watch(const std::string& path); // sets the theme in it, and again each time it's saved. "" stops that
		const std::string& watched();        // that path, "" when there's none
		void reload_changed(); // for update()

		// the same value by value, for an app that lets its user change them one by one like tools::open() does. they're called what
		// they are in a file: "accent", "size.padding", "button.fill.hovered"
		enum e_value { value_color, value_tone, value_number, value_numbers, value_font, value_text, value_shader }; // numbers: two of them, or one for both. shader: its parameters are "fill.window.speed", "none" is without one and "" what the app has
		struct t_value { std::string name; e_value kind; };
		const std::vector<t_value>& values(); // all there are
		std::string value(const t_theme& theme, std::string_view name); // as text, empty when there's none by that name
		bool set_value(t_theme& theme, std::string_view name, std::string_view value); // false when it can't be that, theme stays as it was

		t_color rgb_accent(t_color clr);
		t_color rgb_intensity(t_color clr, float percentage);
		float luminance(t_color clr);
		float contrast(t_color a, t_color b);
		t_color readable(t_color clr, t_color background, float contrast_min); // clr mixed towards white or black just enough to reach contrast_min against background
		t_color text_on(t_color fill); // dark or white text, whichever stands out more from fill
	}

	void keep_in_limits(); // brings the main color, glass and noise back into limits, an opaque main color too. apply() calls it
	void apply(); // keeps the values in limits and works out the accent, every frame
	void set_scale(float new_scale); // scales the sizes above and ui::size from the current scale to new_scale
	void follow_scale(float from);   // for ui::within: another window of the app has another scale, the sizes above are at the one before
}