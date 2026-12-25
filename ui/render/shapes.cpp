#include "../ui.h"

void celosia::render::arrow(t_drawlist* drawlist, t_vec2 center, float radius, t_rgba color, bool sideways) {
	const t_vec2 tip(0.f, 0.75f), left(-0.866f, -0.75f), right(0.866f, -0.75f);
	if (sideways)
		drawlist->fill_triangle(center + t_vec2(tip.y, tip.x) * radius, center + t_vec2(left.y, -left.x) * radius, center + t_vec2(right.y, -right.x) * radius, color);
	else
		drawlist->fill_triangle(center + tip * radius, center + left * radius, center + right * radius, color);
}

void celosia::render::check_mark(t_drawlist* drawlist, t_vec2 pos, float size, t_rgba color) {
	const float thickness = larger(size / 5.f, 1.f);
	size -= thickness * 0.5f;
	pos += t_vec2(thickness * 0.25f, thickness * 0.25f);
	const float third = size / 3.f;
	const t_vec2 corner(pos.x + third, pos.y + size - third * 0.5f);
	const t_vec2 line[] = { { corner.x - third, corner.y - third }, corner, { corner.x + third * 2.f, corner.y - third * 2.f } };
	drawlist->polyline(line, count(line), color, thickness);
}

void celosia::render::cross(t_drawlist* drawlist, t_vec2 center, float size, t_rgba color) {
	const float thickness = larger(size / 6.f, 1.f), half = (size - thickness) * 0.5f;
	drawlist->line(center - t_vec2(half, half), center + t_vec2(half, half), color, thickness);
	drawlist->line(center + t_vec2(half, -half), center + t_vec2(-half, half), color, thickness);
}

static celosia::t_rect around(t_vec2 center, float size, t_vec2 min, t_vec2 max) { return t_rect(whole(center + min * size), whole(center + max * size)); }

void celosia::render::page(t_drawlist* drawlist, t_vec2 center, float size, t_rgba color) {
	const float line = larger(1.f, rounded(size * 0.08f));
	const t_rect page = around(center, size, t_vec2(-0.34f, -0.46f), t_vec2(0.34f, 0.46f));
	drawlist->rect(page.min, page.max, color, size * 0.12f, line);
	for (const float y : { -0.12f, 0.12f }) {
		const t_rect text = around(center, size, t_vec2(-0.16f, y), t_vec2(0.16f, y));
		drawlist->fill_rect(text.min, t_vec2(text.max.x, text.min.y + line), color);
	}
}

void celosia::render::folder(t_drawlist* drawlist, t_vec2 center, float size, t_rgba color) {
	const t_rect tab = around(center, size, t_vec2(-0.48f, -0.4f), t_vec2(0.f, -0.2f)), body = around(center, size, t_vec2(-0.48f, -0.2f), t_vec2(0.48f, 0.4f));
	drawlist->fill_rect(tab.min, tab.max, color, size * 0.12f, corners::top);
	drawlist->fill_rect(body.min, body.max, color, size * 0.12f, corners::right | corners::bottom_left);
}

static celosia::t_rgba over(int grey, celosia::t_rgba color) { // color on an opaque grey
	using namespace celosia;
	const float amount = (color >> 24) / 255.f;
	return rgba(lerp(grey, (int)(color & 0xFF), amount), lerp(grey, (int)(color >> 8 & 0xFF), amount), lerp(grey, (int)(color >> 16 & 0xFF), amount));
}

static float skip(float from, float to, float step) { // as many steps as there are before to
	if (!(to - from > step))
		return from;
	return fabsf(from) < 1e6f ? from + floorf((to - from) / step) * step : to; // from further away they can't be told apart
}

void celosia::render::checkered(t_drawlist* drawlist, const t_rect& rect, t_rgba color, float cell, float rounding) {
	if (color >> 24 == 0xFF) {
		drawlist->fill_rect(rect.min, rect.max, color, rounding);
		return;
	}
	drawlist->fill_rect(rect.min, rect.max, over(204, color), rounding);
	const t_rgba dark = over(128, color);
	bool odd = false;
	t_rect shown = drawlist->clip(); // the others are left out, there can be any number of them
	shown.clip(t_drawlist::frame.window);
	const t_vec2 end = smaller(rect.max, shown.max);
	const float left = skip(rect.min.x, shown.min.x, cell * 2.f);
	for (float y = skip(rect.min.y, shown.min.y, cell * 2.f); y < end.y; y += cell, odd = !odd) {
		const float bottom = smaller(y + cell, rect.max.y);
		for (float x = left + (odd ? cell : 0.f); x < end.x; x += cell * 2.f) {
			const float right = smaller(x + cell, rect.max.x);
			if (bottom <= y || right <= x)
				continue;
			int corners = 0; // the ones that are the whole's too
			if (y <= rect.min.y)
				corners |= (x <= rect.min.x ? corners::top_left : 0) | (right >= rect.max.x ? corners::top_right : 0);
			if (bottom >= rect.max.y)
				corners |= (x <= rect.min.x ? corners::bottom_left : 0) | (right >= rect.max.x ? corners::bottom_right : 0);
			drawlist->fill_rect(t_vec2(x, y), t_vec2(right, bottom), dark, rounding, corners ? corners : corners::none);
		}
	}
}
