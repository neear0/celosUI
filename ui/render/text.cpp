#include "../ui.h"
#include <utility>

// text measured and drawn into any draw list. font nullptr is the current font. t_typeface::draw()
// floors where a line starts, so text lands on whole pixels wherever it's put

static float font_size(t_typeface* font) {
	return font ? font->size : celosia::core::font_size();
}

bool celosia::render::icon(t_drawlist* drawlist, const std::string& icon, t_vec2 center, float size, t_rgba color, bool sideways) {
	if (icon.empty())
		return false;
	t_typeface* font = resources::fonts::get(style::themes::active.fonts.icons.name, rounded(size / style::scale)); // drawn for that size
	const t_vec2 room = text::size(icon.c_str(), nullptr, font);
	bool& turned_back = t_drawlist::frame.mirrored; // like any text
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
	t_vec2 size = (font ? font : core::font())->measure(text, text_end, font_size(font));
	size.x = whole(size.x + 0.99999f); // rounded up to whole pixels, the room it takes
	return size;
}

void celosia::render::text::draw(t_drawlist* drawlist, t_vec2 pos, t_rgba color, const char* text, const char* text_end, t_typeface* font) {
	if (text == text_end || !*text)
		return;
	drawlist->text(pos, color, text, text_end, { .font = font }); // font nullptr: the draw list's, the current one
}

void celosia::render::text::draw(t_drawlist* drawlist, t_vec2 pos, const effects::t_fill& fill, const char* text, const char* text_end, t_typeface* font) {
	const bool filled = effects::begin(drawlist, whole(pos), whole(pos) + size(text, text_end, font), fill, { .color = effects::theme::text });
	draw(drawlist, pos, filled ? white : (t_rgba)style::t_tone(style::tones::text), text, text_end, font);
	effects::end(drawlist);
}

void celosia::render::text::draw_aligned(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_vec2 align, t_rgba color, const char* text, const char* text_end, const t_vec2* known_size, const t_rect* clip) {
	if (text == text_end || !*text)
		return;
	const t_vec2 text_size = known_size ? *known_size : size(text, text_end);
	const t_vec2 clip_min = clip ? clip->min : min, clip_max = clip ? clip->max : max;
	t_vec2 pos = min;
	// clipped on the cpu only when it doesn't fit, a draw without a clip rect is cheaper
	bool clipped = pos.x + text_size.x >= clip_max.x || pos.y + text_size.y >= clip_max.y;
	if (clip)
		clipped |= pos.x < clip_min.x || pos.y < clip_min.y;
	if (align.x > 0.f) pos.x = larger(pos.x, pos.x + (max.x - pos.x - text_size.x) * align.x);
	if (align.y > 0.f) pos.y = larger(pos.y, pos.y + (max.y - pos.y - text_size.y) * align.y);
	const t_rect clip_rect(clip_min, clip_max);
	drawlist->text(pos, color, text, text_end, { .clip = clipped ? &clip_rect : nullptr });
}

std::string_view celosia::render::text::fitting(std::string_view text, float room, t_typeface* font, bool keep_end) {
	const auto width = [&](std::string_view of) { return size(of.data(), of.data() + of.size(), font).x; };
	const std::string_view line = text.substr(0, text.find('\n'));
	if (line.size() == text.size() && width(text) <= room)
		return text;
	const std::string_view dots = "\xE2\x80\xA6";
	const float left = room - width(dots);
	if (left < 0.f)
		return {};
	const auto part = [&](size_t bytes) { // no more of them than that, and only whole characters
		size_t at = keep_end ? line.size() - bytes : bytes;
		while (at > 0 && at < line.size() && (line[at] & 0xC0) == 0x80)
			at += keep_end ? 1 : -1;
		return keep_end ? line.substr(at) : line.substr(0, at);
	};
	size_t fits = 0, over = line.size() + 1;
	while (over - fits > 1) {
		const size_t middle = fits + (over - fits) / 2;
		(width(part(middle)) <= left ? fits : over) = middle;
	}
	std::string_view rest = part(fits);
	static std::string out;
	if (keep_end)
		(out = dots) += rest;
	else {
		while (rest.ends_with(' '))
			rest.remove_suffix(1);
		(out = rest) += dots;
	}
	return out;
}
