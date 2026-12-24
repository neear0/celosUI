#include "demo.h"

void demo::sidebar() {
	using namespace celosia;
	t_drawlist* drawlist_window = core::drawlist();
	render::panel(drawlist_window, t_vec2(0, style::titlebar::height), t_vec2(style::sidebar::width, ui::size.y), style::themes::active.background_darker, style::window::rounding());
	core::set_cursor(t_vec2(style::general::padding.x, style::titlebar::height));
	scroll_area::begin("Sidebar", t_vec2(style::sidebar::width - style::general::padding.x, ui::size.y - style::titlebar::height));
	
	render::tabs({ "Widgets", "Appearance" });

	scroll_area::end();
}
