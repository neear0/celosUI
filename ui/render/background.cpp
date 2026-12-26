#include "../ui.h"

void celosia::render::background() {
	if (accessibility::more_contrast) // the window's own color
		return;
	t_drawlist* drawlist = core::drawlist();
	const t_vec2 min = t_vec2(0.f, 0.f), max = ui::size;
	const float rounding = style::window::rounding();
	if (!effects::draw(drawlist, min, max, style::fills::window, { .rounding = rounding, .color = effects::theme::background }) && style::window::background == style::window::shader) {
		const t_vec4 main = style::general::accent.value;
		const t_vec4 accent = style::themes::rgb_accent(style::general::accent).value;
		t_vec4 base = style::themes::active.background.value;
		base.w = 1.f; // the window is opaque with the shader background, only the rounded corners let the desktop through
		effects::background(drawlist, min, max, base, t_color(main.x, main.y, main.z, 0.55f), t_color(accent.x, accent.y, accent.z, 0.45f), rounding);
	}
	effects::noise(drawlist, min, max, style::window::noise, rounding);
}
