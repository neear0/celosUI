#pragma once

#include "tools.h"
#include "../ui.h"

// what the pages of the tools' window have in common. they're drawn in that window, and what they're about is in the app's: it
// can be looked at and changed inside of a t_there
namespace celosia::tools {
	struct t_there { // the app's window is the one that's worked with, up to the end of the scope
		t_there();
		ui::meanwhile in;
	};

	class t_page {
	public:
		virtual ~t_page() = default;
		virtual void top() {} // what stays over it while it's scrolled
		virtual void draw() = 0;
		virtual void leave() {} // it isn't shown anymore, what it did in the app's window ends
		virtual void point() {} // the one for point() starts with it
	};
	std::unique_ptr<t_page> widgets_page();
	std::unique_ptr<t_page> look_page();
	std::unique_ptr<t_page> shaders_page();
	std::unique_ptr<t_page> costs_page();

	// drawing
	style::t_tone faint(); // of text that explains
	void explain(const char* text, const style::t_tone& color = faint()); // like widgets::paragraph()
	void heading(const char* text, float above = 6.f); // with that much space over it when it isn't the first
	void space(float height); // at scale 1
	t_vec2 text(t_vec2 pos, const std::string& text, const style::t_tone& color, float align = 0.f); // align: 1 ends at pos. its size

	std::string number(double value, int digits); // so many after the point
	const char* kind_of(accessibility::e_role role); // "a button"

	// a value to change is a row with its name, what changes it, and an arrow that puts it back
	template<class N, class V, class B> void value_row(const char* id, const N& name, const V& value, const B& back) {
		core::push_id(id);
		layout::row({ layout::grow(4.f), layout::grow(6.f), layout::fixed(20.f) }, name, value, back);
		core::pop_id();
	}
	bool value_name(std::string_view text, const char* about = nullptr, const char* where = nullptr); // about: a tooltip. with where, what a screen reader says, it can be held down to see where in the app it is: true meanwhile
	bool put_back(const std::string& name, bool other, const char* was); // an arrow that's there once it's another value than it was, true when it's clicked
	bool value_slider(const std::string& name, float* value, float from, float to, int digits, float least = -FLT_MAX); // and a box to type it in, down to least. the slider goes by so many digits after the point. true when it changed
	bool begin_color(const std::string& name, const std::string& value, const t_vec4& color); // a swatch with a popup to pick another one in. true while that's open, it's up to popup::end() then
	struct t_swatch { const char* name; t_vec4 color; };
	int theme_colors(std::span<const t_swatch> colors, int picked); // for that popup, the ones that follow the theme. the one that was clicked, or -1

	float scale_end(float value); // the next number a scale could end at
	int digits_for(float most);   // so many after the point for values up to that
	std::string hex(const t_vec4& color, bool alpha); // #RRGGBB, or #RRGGBBAA
}
