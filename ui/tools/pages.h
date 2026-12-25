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
	};
	std::unique_ptr<t_page> costs_page();
	std::unique_ptr<t_page> look_page();

	// drawing
	style::t_tone faint(); // of text that explains
	void explain(const char* text); // like widgets::paragraph()
	void heading(const char* text);
	void space(float height); // at scale 1
	t_vec2 text(t_vec2 pos, const std::string& text, const style::t_tone& color, float align = 0.f); // align: 1 ends at pos. its size

	std::string number(double value, int digits); // so many after the point
}
