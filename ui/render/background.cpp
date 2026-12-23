#include "../ui.h"

void celosia::render::background() {
	if (accessibility::more_contrast) // the window's own color
		return;
	ImDrawList* drawlist = core::drawlist();
	const ImVec2 min = ImVec2(0.f, 0.f), max = ui::size;
	const float rounding = style::window::rounding();
	if (!effects::draw(drawlist, min, max, style::fills::window, { rounding }) && style::window::background == style::window::shader) {
		const ImVec4 main = style::general::accent.Value;
		const ImVec4 accent = style::themes::rgb_accent(style::general::accent).Value;
		ImVec4 base = style::themes::active.background.Value;
		base.w = 1.f; // the window is opaque with the shader background, only the rounded corners let the desktop through
		effects::background(drawlist, min, max, base, ImColor(main.x, main.y, main.z, 0.55f), ImColor(accent.x, accent.y, accent.z, 0.45f), rounding);
	}
	effects::noise(drawlist, min, max, style::window::noise, rounding);
}
