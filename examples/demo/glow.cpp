#include "glow.h"

using namespace celosia;

static constexpr int tile = 32; // the picture has two of them: a dot, and what a hair looks like across
static constexpr float left = 0.5f / (tile * 2), middle = 0.5f - left, hair_from = 0.5f + left, hair_to = 1.f - left, edge = 0.5f / tile;

void demo::glow_images() {
	static std::vector<unsigned char> png;
	std::vector<unsigned char> rgba(tile * tile * 2 * 4, 255);
	for (int y = 0; y < tile; y++)
		for (int x = 0; x < tile * 2; x++) {
			const float across = ((x % tile) + 0.5f) / tile * 2.f - 1.f, down = (y + 0.5f) / tile * 2.f - 1.f;
			float alpha;
			if (x < tile) { // a small bright middle with light around it
				const float away = sqrtf(across * across + down * down);
				alpha = saturate(1.f - away) * (0.75f * expf(-away * away * 14.f) + 0.25f * expf(-away * 2.f)) * 1.25f;
			}
			else
				alpha = saturate((1.f - fabsf(across)) * 1.8f);
			rgba[(y * tile * 2 + x) * 4 + 3] = (unsigned char)(saturate(alpha) * 255.f + 0.5f);
		}
	png = resources::images::png(rgba, tile * 2, tile);
	resources::images::add("glow", png.data(), (int)png.size());
}

demo::t_brush::t_brush(t_drawlist* drawlist) : drawlist(drawlist) { drawlist->push_texture(resources::images::get("glow").texture); }

demo::t_brush::~t_brush() {
	give_back();
	drawlist->pop_texture();
}

void demo::t_brush::give_back() {
	if (vertex)
		drawlist->give_back(index_room, vertex_room);
}

void demo::t_brush::more() {
	give_back();
	vertex_room = 8192, index_room = 16384;
	const t_drawlist::t_room room = drawlist->reserve(index_room, vertex_room);
	vertex = room.vertices, index = room.indices, next = room.first;
}

void demo::t_brush::quad(const t_vec2& min, const t_vec2& max, t_rgba color) {
	room(6, 4);
	vertex[0] = { min, t_vec2(left, edge), color };
	vertex[1] = { t_vec2(max.x, min.y), t_vec2(middle, edge), color };
	vertex[2] = { max, t_vec2(middle, 1.f - edge), color };
	vertex[3] = { t_vec2(min.x, max.y), t_vec2(left, 1.f - edge), color };
	for (const int corner : { 0, 1, 2, 0, 2, 3 })
		*index++ = (t_index)(next + corner);
	vertex += 4, next += 4, vertex_room -= 4, index_room -= 6;
}

static t_vec2 across(const t_vec2& from, const t_vec2& to) { // to its side, one long
	const t_vec2 way = to - from;
	const float length = sqrtf(way.x * way.x + way.y * way.y);
	return length > 0.0001f ? t_vec2(-way.y / length, way.x / length) : t_vec2(1.f, 0.f);
}

void demo::t_brush::streak(const t_vec2& from, const t_vec2& to, float width, t_rgba tail, t_rgba head) {
	room(6, 4);
	const t_vec2 side = across(from, to) * width;
	vertex[0] = { from - side * 0.4f, t_vec2(hair_from, 0.5f), tail };
	vertex[1] = { from + side * 0.4f, t_vec2(hair_to, 0.5f), tail };
	vertex[2] = { to + side, t_vec2(hair_to, 0.5f), head };
	vertex[3] = { to - side, t_vec2(hair_from, 0.5f), head };
	for (const int corner : { 0, 1, 2, 0, 2, 3 })
		*index++ = (t_index)(next + corner);
	vertex += 4, next += 4, vertex_room -= 4, index_room -= 6;
}

void demo::t_brush::hair(const t_vec2 (&points)[3], float width, float thin, const t_rgba (&colors)[3]) {
	room(12, 6);
	const t_vec2 sides[3] = { across(points[0], points[1]) * width, across(points[0], points[2]) * lerp(width, thin, 0.4f), across(points[1], points[2]) * thin };
	for (int i = 0; i < 3; i++) {
		vertex[i * 2] = { points[i] - sides[i], t_vec2(hair_from, 0.5f), colors[i] };
		vertex[i * 2 + 1] = { points[i] + sides[i], t_vec2(hair_to, 0.5f), colors[i] };
	}
	for (const int corner : { 0, 1, 3, 0, 3, 2, 2, 3, 5, 2, 5, 4 })
		*index++ = (t_index)(next + corner);
	vertex += 6, next += 6, vertex_room -= 6, index_room -= 12;
}
