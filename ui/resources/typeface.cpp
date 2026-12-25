#include "../ui.h"
#include "breaks.h"
#include "shaping.h"

// text a character at a time: how wide it is, where its lines end, and drawing it. what has to be put together first (from right to
// left, joined letters) goes to shaping.cpp

using namespace celosia;
namespace shaping = celosia::resources::shaping;

void t_characters::clear() {
	advances.fill(-1.f);
	places.fill(-1);
	pages.clear();
	all.clear();
}

void t_characters::add(unsigned int c, const t_character& character) {
	const int place = all.size();
	all.push_back(character);
	if (c < first_ones) {
		places[c] = place;
		advances[c] = character.advance;
		return;
	}
	const unsigned int page = c >> 8;
	if (page >= pages.size())
		pages.resize(page + 1);
	if (!pages[page]) {
		pages[page] = std::make_unique<std::array<int, 256>>();
		pages[page]->fill(-1);
	}
	(*pages[page])[c & 0xFF] = place;
}

const t_character& t_typeface::character(unsigned int c) const {
	if (const t_character* there = characters.find(c))
		return *there;
	resources::fonts::load(const_cast<t_typeface*>(this), c);
	const t_character* const loaded = characters.find(c);
	assert(loaded);
	return *loaded;
}

static inline int next(const char* text, const char* end, unsigned int* c) {
	*c = (unsigned char)*text;
	const int length = *c < 0x80 ? 1 : read_character(c, text, end);
	if (resources::fonts::joins && text + length < end) // an emoji, or what comes after it can make it one
		if (const unsigned char after = (unsigned char)text[length]; *c >= 0x1F000 || after == 0xEF || after == 0xE2 || after == 0xF0)
			if (const int joined = resources::fonts::join(text, end, c))
				return joined;
	return length;
}
int celosia::resources::fonts::next(const char* text, const char* end, unsigned int* c) { return ::next(text, end, c); }

static bool is_blank(unsigned int c) { return c == ' ' || c == '\t'; }

static const char* next_line(const char* text, const char* end) { // the one after a line that ended there, without the spaces it broke at
	while (text < end && is_blank(*text))
		text++;
	return text < end && *text == '\n' ? text + 1 : text;
}

const char* t_typeface::wrap(const char* text, const char* end, float width) const {
	const char* line = text;
	float line_width = 0.f;
	for (const char* at = text; at < end; ) {
		unsigned int c;
		const char* const after = at + ::next(at, end, &c);
		if (c == '\n') {
			line = after;
			line_width = 0.f;
		}
		else if (c != '\r') {
			line_width += advance(c);
			if (line_width > width && !is_blank(c) && c != 0x3000) { // spaces hang over the end
				const char* const next = line + resources::breaks::last({ line, (size_t)(end - line) }, 0, (int)(at - line));
				if (next == line) // what can't be broken and doesn't fit is cut anywhere, but after a character, or this never ends
					return at > line ? at : after;
				const char* line_end = next;
				while (line_end > line && is_blank(line_end[-1]))
					line_end--;
				return line_end > line ? line_end : next;
			}
		}
		at = after;
	}
	return end;
}

t_vec2 t_typeface::measure(const char* text, const char* end, float height, float wrap_width) const {
	if (!end)
		end = text ? text + strlen(text) : text; // an empty string_view has none
	if (height <= 0.f)
		height = size;
	const float scale = height / size;
	const char* at = text;
	float line_width = 0.f;

	if (wrap_width <= 0.f) { // nearly all text is one line of ascii, the rest is for what comes after it
		float before = 0.f;
		for (; at < end && (unsigned char)(*at - 32) < 96 && characters.advances[(unsigned char)*at] >= 0.f; at++) {
			before = line_width;
			line_width += characters.advances[(unsigned char)*at] * scale;
		}
		if (at == end)
			return t_vec2(line_width, height);
		if (at > text && (unsigned char)*at >= 0x80) { // it may be drawn together with the one before it
			at--;
			line_width = before;
		}
	}
	if (shaping::needed(text, end)) {
		const shaping::t_layout& layout = shaping::layout(const_cast<t_typeface*>(this), { text, (size_t)(end - text) }, wrap_width / scale);
		return t_vec2(layout.width * scale, layout.lines.size() * size * scale);
	}

	t_vec2 out;
	const char* line_end = nullptr; // where it wraps, null until that's known
	while (at < end) {
		if (wrap_width > 0.f) {
			if (!line_end)
				line_end = wrap(at, end, wrap_width / scale);
			if (at >= line_end) {
				out.x = larger(out.x, line_width);
				out.y += height;
				line_width = 0.f;
				line_end = nullptr;
				at = next_line(at, end);
				continue;
			}
		}
		unsigned int c;
		at += ::next(at, end, &c);
		if (c == '\n') {
			out.x = larger(out.x, line_width);
			out.y += height;
			line_width = 0.f;
		}
		else if (c != '\r')
			line_width += advance(c) * scale;
	}
	out.x = larger(out.x, line_width);
	if (line_width > 0.f || out.y == 0.f)
		out.y += height;
	return out;
}

static bool cut_off(t_vec2* min, t_vec2* max, t_vec2* uv_min, t_vec2* uv_max, const t_rect& clip) { // false when nothing is left
	if (min->x < clip.min.x) {
		uv_min->x += (1.f - (max->x - clip.min.x) / (max->x - min->x)) * (uv_max->x - uv_min->x);
		min->x = clip.min.x;
	}
	if (min->y < clip.min.y) {
		uv_min->y += (1.f - (max->y - clip.min.y) / (max->y - min->y)) * (uv_max->y - uv_min->y);
		min->y = clip.min.y;
	}
	if (max->x > clip.max.x) {
		uv_max->x = uv_min->x + (clip.max.x - min->x) / (max->x - min->x) * (uv_max->x - uv_min->x);
		max->x = clip.max.x;
	}
	if (max->y > clip.max.y) {
		uv_max->y = uv_min->y + (clip.max.y - min->y) / (max->y - min->y) * (uv_max->y - uv_min->y);
		max->y = clip.max.y;
	}
	return min->y < max->y;
}

void t_typeface::draw(t_drawlist* drawlist, const t_vec2& pos, t_rgba color, const char* text, const char* end, float height, float wrap_width, const t_rect& clip, bool cut) const {
	const float left = whole(pos.x), scale = height / size;
	float x = left, y = whole(pos.y);
	if (y > clip.max.y)
		return;
	if (shaping::needed(text, end)) {
		t_typeface* const font = const_cast<t_typeface*>(this);
		shaping::draw(drawlist, font, scale, pos, color, clip, shaping::layout(font, { text, (size_t)(end - text) }, wrap_width / scale), cut);
		return;
	}
	const bool wraps = wrap_width > 0.f;
	const float width = wrap_width / scale;
	height = size * scale;

	const char* at = text;
	for (; at < end && y + height < clip.min.y; y += height) { // the lines above the clip rect
		const char* const newline = (const char*)memchr(at, '\n', end - at);
		at = wraps ? next_line(wrap(at, newline ? newline : end, width), end) : newline ? newline + 1 : end;
	}

	constexpr int most = 10000; // characters at once, an index doesn't reach further than 16384 of them
	const t_rgba untinted = color | 0x00FFFFFFu;
	const char* line_end = nullptr;
	while (at < end && y <= clip.max.y) {
		const int count = smaller((int)(end - at), most); // of bytes, it's at most as many characters
		const char* const stop = at + count;
		const t_drawlist::t_room room = drawlist->reserve(count * 6, count * 4);
		t_vertex* v = room.vertices;
		t_index* index = room.indices;
		t_index first = room.first;
		while (at < stop) {
			if (wraps) {
				if (!line_end)
					line_end = wrap(at, end, width);
				if (at >= line_end) {
					x = left;
					y += height;
					line_end = nullptr;
					at = next_line(at, end);
					if (y > clip.max.y)
						break;
					continue;
				}
			}
			unsigned int c;
			at += ::next(at, end, &c);
			if (c == '\n') {
				x = left;
				y += height;
				if (y > clip.max.y)
					break;
				continue;
			}
			if (c == '\r')
				continue;

			const t_character& what = character(c);
			if (what.visible) {
				t_vec2 low(x + what.min.x * scale, y + what.min.y * scale), high(x + what.max.x * scale, y + what.max.y * scale);
				t_vec2 uv_min = what.uv_min, uv_max = what.uv_max;
				if (low.x <= clip.max.x && high.x >= clip.min.x && (!cut || cut_off(&low, &high, &uv_min, &uv_max, clip))) {
					const t_rgba tint = what.colored ? untinted : color;
					v[0] = { low, uv_min, tint };
					v[1] = { t_vec2(high.x, low.y), t_vec2(uv_max.x, uv_min.y), tint };
					v[2] = { high, uv_max, tint };
					v[3] = { t_vec2(low.x, high.y), t_vec2(uv_min.x, uv_max.y), tint };
					index[0] = first;
					index[1] = (t_index)(first + 1);
					index[2] = (t_index)(first + 2);
					index[3] = first;
					index[4] = (t_index)(first + 2);
					index[5] = (t_index)(first + 3);
					v += 4;
					index += 6;
					first += 4;
				}
			}
			x += what.advance * scale;
		}
		drawlist->give_back(count * 6 - (int)(index - room.indices), count * 4 - (int)(v - room.vertices));
	}
}
