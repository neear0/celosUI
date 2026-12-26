#include "../ui.h"

void celosia::render::panel(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color color, float rounding) {
	if (accessibility::more_contrast) {
		drawlist->fill_rect(min, max, color, rounding);
		drawlist->rect(min, max, style::t_tone(style::tones::text), rounding, larger(1.f, rounded(style::scale)));
	}
	else if (effects::draw(drawlist, min, max, style::fills::panel, { .rounding = rounding, .color = color }))
		; // the shader is all of it
	else if (style::window::background == style::window::shader || style::fills::window) { // frosted glass over the animated background, tinted with the panel's color
		color.value.w *= 0.7f; // a lighter tint than the flat fill, or the glass doesn't read as glass
		effects::blur(drawlist, min, max, color, rounding, style::window::glass_blur);
	}
	else { // over the os blur, as see-through as the window's background
		color.value.w = style::window::glass_alpha(color.value.w * style::window::glass_cover());
		drawlist->fill_rect(min, max, color, rounding);
	}
	effects::noise(drawlist, min, max, style::window::noise, rounding); // grain on the panel as well, with the shader background the blur would smooth the window's away
}
