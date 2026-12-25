#include "../ui.h"

void celosia::render::arrow(t_drawlist* drawlist, t_vec2 center, float radius, t_rgba color, bool sideways) {
	const t_vec2 tip(0.f, 0.75f), left(-0.866f, -0.75f), right(0.866f, -0.75f);
	if (sideways)
		drawlist->AddTriangleFilled(center + t_vec2(tip.y, tip.x) * radius, center + t_vec2(left.y, -left.x) * radius, center + t_vec2(right.y, -right.x) * radius, color);
	else
		drawlist->AddTriangleFilled(center + tip * radius, center + left * radius, center + right * radius, color);
}

void celosia::render::check_mark(t_drawlist* drawlist, t_vec2 pos, float size, t_rgba color) {
	const float thickness = larger(size / 5.f, 1.f);
	size -= thickness * 0.5f;
	pos += t_vec2(thickness * 0.25f, thickness * 0.25f);
	const float third = size / 3.f;
	const t_vec2 corner(pos.x + third, pos.y + size - third * 0.5f);
	const t_vec2 line[] = { { corner.x - third, corner.y - third }, corner, { corner.x + third * 2.f, corner.y - third * 2.f } };
	drawlist->AddPolyline(line, count(line), color, 0, thickness);
}

static celosia::t_rgba over(int grey, celosia::t_rgba color) { // color on an opaque grey
	using namespace celosia;
	const float amount = (color >> 24) / 255.f;
	return rgba(lerp(grey, (int)(color & 0xFF), amount), lerp(grey, (int)(color >> 8 & 0xFF), amount), lerp(grey, (int)(color >> 16 & 0xFF), amount));
}

void celosia::render::checkered(t_drawlist* drawlist, const t_rect& rect, t_rgba color, float cell, float rounding) {
	if (color >> 24 == 0xFF) {
		drawlist->AddRectFilled(rect.Min, rect.Max, color, rounding);
		return;
	}
	drawlist->AddRectFilled(rect.Min, rect.Max, over(204, color), rounding);
	const t_rgba dark = over(128, color);
	bool odd = false;
	for (float y = rect.Min.y; y < rect.Max.y; y += cell, odd = !odd) {
		const float bottom = smaller(y + cell, rect.Max.y);
		for (float x = rect.Min.x + (odd ? cell : 0.f); x < rect.Max.x; x += cell * 2.f) {
			const float right = smaller(x + cell, rect.Max.x);
			if (bottom <= y || right <= x)
				continue;
			int corners = 0; // the ones that are the whole's too
			if (y <= rect.Min.y)
				corners |= (x <= rect.Min.x ? ImDrawFlags_RoundCornersTopLeft : 0) | (right >= rect.Max.x ? ImDrawFlags_RoundCornersTopRight : 0);
			if (bottom >= rect.Max.y)
				corners |= (x <= rect.Min.x ? ImDrawFlags_RoundCornersBottomLeft : 0) | (right >= rect.Max.x ? ImDrawFlags_RoundCornersBottomRight : 0);
			drawlist->AddRectFilled(t_vec2(x, y), t_vec2(right, bottom), dark, rounding, corners ? corners : ImDrawFlags_RoundCornersNone);
		}
	}
}
