#include "../ui.h"
#include <utility>

// text measured and drawn with ImGui's fonts into any draw list. font nullptr is the current font. t_typeface::RenderText
// floors where a line starts, so text lands on whole pixels wherever it's put

static float font_size(t_typeface* font) {
	return font ? font->FontSize : celosia::core::font_size();
}

bool celosia::render::icon(t_drawlist* drawlist, const std::string& icon, t_vec2 center, float size, t_rgba color, bool sideways) {
	if (icon.empty())
		return false;
	t_typeface* font = resources::fonts::get(style::themes::active.fonts.icons.name, rounded(size / style::scale)); // drawn for that size
	const t_vec2 room = text::size(icon.c_str(), nullptr, font);
	bool& turned_back = drawlist->_Data->Mirrored; // like any text
	const bool before = std::exchange(turned_back, turned_back && !sideways);
	text::draw(drawlist, center - room * 0.5f, color, icon.c_str(), nullptr, font);
	turned_back = before;
	return true;
}

const char* celosia::render::text::label_end(const char* label) {
	const char* end = label;
	while (*end && !(end[0] == '#' && end[1] == '#'))
		end++;
	return end;
}

t_vec2 celosia::render::text::size(const char* text, const char* text_end, t_typeface* font) {
	if (text == text_end || !*text)
		return t_vec2(0.f, font_size(font));
	t_vec2 size = (font ? font : core::font())->CalcTextSizeA(font_size(font), FLT_MAX, 0.f, text, text_end);
	size.x = whole(size.x + 0.99999f); // rounded up to whole pixels, the room it takes
	return size;
}

void celosia::render::text::draw(t_drawlist* drawlist, t_vec2 pos, t_rgba color, const char* text, const char* text_end, t_typeface* font) {
	if (text == text_end || !*text)
		return;
	drawlist->AddText(font, font ? font->FontSize : 0.f, pos, color, text, text_end); // font nullptr: the draw list's, the current one
}

void celosia::render::text::draw(t_drawlist* drawlist, t_vec2 pos, const effects::t_fill& fill, const char* text, const char* text_end, t_typeface* font) {
	const bool filled = effects::begin(drawlist, whole(pos), whole(pos) + size(text, text_end, font), fill);
	draw(drawlist, pos, filled ? white : (t_rgba)style::t_tone(style::tones::text), text, text_end, font);
	effects::end(drawlist);
}

void celosia::render::text::draw_aligned(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_vec2 align, t_rgba color, const char* text, const char* text_end, const t_vec2* known_size, const t_rect* clip) {
	if (text == text_end || !*text)
		return;
	const t_vec2 text_size = known_size ? *known_size : size(text, text_end);
	const t_vec2 clip_min = clip ? clip->Min : min, clip_max = clip ? clip->Max : max;
	t_vec2 pos = min;
	// clipped on the cpu only when it doesn't fit, a draw without a clip rect is cheaper
	bool clipped = pos.x + text_size.x >= clip_max.x || pos.y + text_size.y >= clip_max.y;
	if (clip)
		clipped |= pos.x < clip_min.x || pos.y < clip_min.y;
	if (align.x > 0.f) pos.x = larger(pos.x, pos.x + (max.x - pos.x - text_size.x) * align.x);
	if (align.y > 0.f) pos.y = larger(pos.y, pos.y + (max.y - pos.y - text_size.y) * align.y);
	const t_vec4 clip_rect(clip_min.x, clip_min.y, clip_max.x, clip_max.y);
	drawlist->AddText(nullptr, 0.f, pos, color, text, text_end, 0.f, clipped ? &clip_rect : nullptr);
}
