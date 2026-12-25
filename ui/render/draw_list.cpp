#include "../ui.h"
#if defined(__SSE__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

// shapes become triangles here. there's no multisampling, so each has an edge that fades out over a pixel: a filled one gets a
// second outline of see-through vertices around it, and a line is a strip of the picture of a line that's in the fonts' texture. round
// corners and circles are quads, the renderer's shader finds their edge.
// how arcs are divided, lines are joined and edges are faded comes from dear imgui (MIT, omar cornut), so shapes are on the same
// pixels as they were with it

using namespace celosia;

static constexpr t_rgba opaque = 0xFF000000u; // the alpha
static constexpr int most_vertices = 0xFFFF; // that a draw's indices reach
static bool invisible(t_rgba color) { return (color & opaque) == 0; }

void celosia::reset_drawing(const t_drawlist*, const t_draw*) { std::abort(); }

// circles

static constexpr int around = 48; // points of a circle that are worked out before
static constexpr float off_by = 0.3f; // pixels, how far a circle's sides may be from a round one's

static int sides(float radius) { // that a circle needs, an even number
	const auto needed = [](float r) {
		const int least = (int)smaller(ceilf(pi / acosf(1.f - smaller(off_by, r) / r)), 512.f); // it's infinite for a huge one
		return clamp((least + 1) / 2 * 2, 4, 512);
	};
	static const auto known = [needed] {
		std::array<int, 64> out;
		out[0] = around;
		for (int i = 1; i < (int)out.size(); i++)
			out[i] = needed((float)i);
		return out;
	}();
	return radius < (float)(known.size() - 1) ? known[(int)(radius + 0.999999f)] : needed(radius);
}

static t_vec2 direction(int point) {
	static const auto points = [] {
		std::array<t_vec2, around> out;
		for (int i = 0; i < around; i++) {
			const float angle = (float)i * 2.f * pi / (float)around;
			out[i] = t_vec2(cosf(angle), sinf(angle));
		}
		return out;
	}();
	point %= around;
	return points[point < 0 ? point + around : point];
}

void t_drawlist::arc(const t_vec2& center, float radius, int from, int to) { // by those points, both of them included
	if (radius < 0.5f) {
		path.push_back(center);
		return;
	}
	const int way = to < from ? -1 : 1, length = abs(to - from);
	const int step = clamp(around / sides(radius), 1, around / 4);
	int first_step = step;
	const int left_over = length % step;
	if (left_over > 0) // not a long side and a short one at the end, the first and the last share it
		first_step -= (step - left_over) / 2;
	for (int at = 0, next = first_step; at <= length; at += next, next = step)
		path.push_back(center + direction(from + at * way) * radius);
	if (left_over > 0)
		path.push_back(center + direction(to) * radius);
}

void t_drawlist::path_arc(const t_vec2& center, float radius, float from, float to, int segments) {
	if (!(radius >= 0.5f)) {
		path.push_back(center);
		return;
	}
	if (!(fabsf(from) < 1e6f && fabsf(to) < 1e6f)) // there's no telling where that is
		return;
	to = clamp(to, from - pi * 4.f, from + pi * 4.f); // it's all there after the first time around
	const auto point = [&](float angle) { path.push_back(t_vec2(center.x + cosf(angle) * radius, center.y + sinf(angle) * radius)); };
	static const float largest = off_by / (1.f - cosf(pi / (float)around)); // up to there the known points are enough
	if (segments <= 0 && radius <= largest) {
		const bool back = to < from;
		const float first = around * from / (pi * 2.f), last = around * to / (pi * 2.f);
		const int a = (int)(back ? floorf(first) : ceilf(first)), b = (int)(back ? ceilf(last) : floorf(last));
		if (fabsf(a * pi * 2.f / around - from) >= 1e-5f)
			point(from);
		if (back ? a > b : b > a)
			arc(center, radius, a, b);
		if (fabsf(to - b * pi * 2.f / around) >= 1e-5f)
			point(to);
		return;
	}
	if (segments <= 0) {
		const float length = fabsf(to - from);
		segments = larger(larger((int)ceilf(sides(radius) * length / (pi * 2.f)), (int)smaller(2.f * pi / length, 64.f)), 1); // a short one is still round, however short it is
	}
	for (int i = 0; i <= segments; i++)
		point(from + (float)i / (float)segments * (to - from));
}

static float fitting(const t_vec2& size, float rounding, int corners) { // as round as there's room for
	if (rounding < 0.5f)
		return rounding;
	const auto both = [corners](int which) { return (corners & which) == which; };
	rounding = smaller(rounding, fabsf(size.x) * (both(corners::top) || both(corners::bottom) ? 0.5f : 1.f) - 1.f);
	return smaller(rounding, fabsf(size.y) * (both(corners::left) || both(corners::right) ? 0.5f : 1.f) - 1.f);
}

void t_drawlist::path_rect(const t_vec2& min, const t_vec2& max, float rounding, int corners) {
	rounding = fitting(max - min, rounding, corners);
	if (rounding < 0.5f || corners == corners::none) {
		path_to(min);
		path_to(t_vec2(max.x, min.y));
		path_to(max);
		path_to(t_vec2(min.x, max.y));
		return;
	}
	const auto corner = [&](int which, float x, float inward_x, float y, float inward_y, int quarter) {
		const float r = corners & which ? rounding : 0.f;
		arc(t_vec2(x + r * inward_x, y + r * inward_y), r, quarter * around / 4, (quarter + 1) * around / 4);
	};
	corner(corners::top_left, min.x, 1.f, min.y, 1.f, 2);
	corner(corners::top_right, max.x, -1.f, min.y, 1.f, 3);
	corner(corners::bottom_right, max.x, -1.f, max.y, -1.f, 0);
	corner(corners::bottom_left, min.x, 1.f, max.y, -1.f, 1);
}

void t_drawlist::path_curve(const t_vec2& b, const t_vec2& c, const t_vec2& to, int segments) {
	const t_vec2 a = path.back();
	if (segments <= 0) // how much longer the way by its points is than the straight one says how bent it is
		segments = larger((int)smaller(ceilf(sqrtf(sqrtf(length_squared(a - b * 2.f + c)) + sqrtf(length_squared(b - c * 2.f + to))) * 1.6f), 64.f), 1);
	for (int i = 1; i <= segments; i++) {
		const float t = (float)i / (float)segments, s = 1.f - t;
		path.push_back(a * (s * s * s) + b * (3.f * s * s * t) + c * (3.f * s * t * t) + to * (t * t * t));
	}
}

void t_drawlist::stroke(t_rgba color, float thickness, bool closed) {
	polyline(path.data(), path.size(), color, thickness, closed);
	path.clear();
}

void t_drawlist::fill_path(t_rgba color) {
	fill_polygon(path.data(), path.size(), color);
	path.clear();
}

// lines and filled shapes

static float one_over_root(float value) {
#if defined(__SSE__) || defined(_M_X64)
	return _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(value)));
#else
	return 1.f / sqrtf(value);
#endif
}

static t_vec2 across(const t_vec2& a, const t_vec2& b) { // to the left of the way from a to b, a pixel long
	const t_vec2 way = b - a;
	const float length = length_squared(way);
	const float scale = length > 0.f ? one_over_root(length) : 1.f;
	return t_vec2(way.y * scale, -(way.x * scale));
}

static t_vec2 between(const t_vec2& a, const t_vec2& b) { // of two sides, where their edges meet a pixel away. not too far out at a sharp corner
	t_vec2 out((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
	const float length = length_squared(out);
	if (length > 0.000001f) {
		const float scale = smaller(1.f / length, 100.f);
		out.x *= scale;
		out.y *= scale;
	}
	return out;
}

static t_vec2* scratch(int count) { // one for each side
	static t_buffer<t_vec2> sides;
	sides.resize(count);
	return sides.data();
}

void t_drawlist::polyline(const t_vec2* points, int count, t_rgba color, float thickness, bool closed) {
	if (count < 2 || invisible(color))
		return;
	thickness = larger(thickness, 1.f);
	const int pixels = (int)smaller(thickness, (float)widest_line);
	const bool pictured = pixels < widest_line && thickness - pixels <= 0.00001f; // the texture has a line like that
	const int segments = closed ? count : count - 1;
	const int each = pictured ? 2 : 4; // vertices at a point, from one side of the line to the other

	t_vec2* const normals = scratch(count);
	for (int i = 0; i < segments; i++)
		normals[i] = across(points[i], points[i + 1 == count ? 0 : i + 1]);
	if (!closed)
		normals[count - 1] = normals[count - 2];

	const float inner = (thickness - 1.f) * 0.5f, outer = pictured ? thickness * 0.5f + 1.f : inner + 1.f;
	const t_vec4 line = frame.lines[pictured ? pixels : 0];
	const t_vec2 uv_left(line.x, line.y), uv_right(line.z, line.w), plain = frame.white;
	const t_rgba faded = color & ~opaque;
	const auto write_point = [&](int i, t_vertex* v) {
		const t_vec2 normal = i == 0 && !closed ? normals[0] : between(normals[i == 0 ? count - 1 : i - 1], normals[i]);
		const t_vec2 out(normal.x * outer, normal.y * outer), in(normal.x * inner, normal.y * inner);
		if (pictured) {
			v[0] = { points[i] + out, uv_left, color };
			v[1] = { points[i] - out, uv_right, color };
		}
		else {
			v[0] = { points[i] + out, plain, faded };
			v[1] = { points[i] + in, plain, color };
			v[2] = { points[i] - in, plain, color };
			v[3] = { points[i] - out, plain, faded };
		}
	};

	static constexpr int strip[] = { 1,0, 0,0, 0,1,  1,1, 0,1, 1,0 }; // pairs: at the segment's end or its beginning, and which vertex there
	static constexpr int strips[] = { 1,1, 0,1, 0,2,  0,2, 1,2, 1,1,  1,1, 0,1, 0,0,  0,0, 1,0, 1,1,  1,2, 0,2, 0,3,  0,3, 1,3, 1,2 };
	const int* const pattern = pictured ? strip : strips;
	const int per_segment = (each - 1) * 6;
	const int most = most_vertices / each; // points that indices reach. a longer line is in parts, each begins with the point the last one ended with
	for (int from = 0, here = 0; from < segments; from += here) {
		here = count <= most ? segments : smaller(segments - from, most - 1);
		const int there = count <= most ? count : here + 1; // points
		const t_room room = reserve(here * per_segment, there * each);
		for (int i = 0; i < there; i++)
			write_point(from + i == count ? 0 : from + i, room.vertices + i * each);
		t_index* index = room.indices;
		for (int i = 0; i < here; i++) {
			const int ends[2] = { room.first + i * each, room.first + (i + 1 == there ? 0 : i + 1) * each };
			for (int k = 0; k < per_segment; k++)
				*index++ = (t_index)(ends[pattern[k * 2]] + pattern[k * 2 + 1]);
		}
	}
}

void t_drawlist::fill_polygon(const t_vec2* points, int count, t_rgba color) {
	if (count < 3 || invisible(color))
		return;
	if (const int most = most_vertices / 2; count > most) { // that's far more than one a pixel, some of them are enough
		const int step = (count + most - 1) / most;
		static t_buffer<t_vec2> some;
		some.clear();
		for (int i = 0; i < count; i += step)
			some.push_back(points[i]);
		points = some.data();
		count = some.size();
	}
	const t_room room = reserve((count - 2) * 3 + count * 6, count * 2); // each point has a vertex half a pixel inside, and a faded one as far outside
	t_index* index = room.indices;
	const auto triangle = [&index, first = room.first](int a, int b, int c) {
		index[0] = (t_index)(first + a);
		index[1] = (t_index)(first + b);
		index[2] = (t_index)(first + c);
		index += 3;
	};
	for (int i = 2; i < count; i++)
		triangle(0, (i - 1) * 2, i * 2);

	t_vec2* const normals = scratch(count);
	for (int last = count - 1, i = 0; i < count; last = i++)
		normals[last] = across(points[last], points[i]);
	const t_vec2 uv = frame.white;
	const t_rgba faded = color & ~opaque;
	for (int last = count - 1, i = 0; i < count; last = i++) {
		const t_vec2 normal = between(normals[last], normals[i]) * 0.5f;
		room.vertices[i * 2] = { points[i] - normal, uv, color };
		room.vertices[i * 2 + 1] = { points[i] + normal, uv, faded };
		triangle(i * 2, last * 2, last * 2 + 1);
		triangle(last * 2 + 1, i * 2 + 1, i * 2);
	}
}

void t_drawlist::line(const t_vec2& a, const t_vec2& b, t_rgba color, float thickness) {
	const t_vec2 points[] = { a + t_vec2(0.5f, 0.5f), b + t_vec2(0.5f, 0.5f) };
	polyline(points, 2, color, thickness);
}

void t_drawlist::rect(const t_vec2& min, const t_vec2& max, t_rgba color, float rounding, float thickness, int corners) {
	if (invisible(color))
		return;
	const t_vec2 middle_min = min + t_vec2(0.5f, 0.5f), middle_max = max - t_vec2(0.5f, 0.5f); // of the line
	thickness = larger(thickness, 1.f);
	const float radius = fitting(middle_max - middle_min, rounding, corners), half = thickness * 0.5f;
	if (radius >= 0.5f && corners != corners::none && round(middle_min - t_vec2(half, half), middle_max + t_vec2(half, half), radius + half, color, corners, thickness))
		return;
	path_rect(middle_min, middle_max, rounding, corners);
	stroke(color, thickness, true);
}

void t_drawlist::circle(const t_vec2& center, float radius, t_rgba color, float thickness, int segments) {
	if (invisible(color) || radius < 0.5f)
		return;
	thickness = larger(thickness, 1.f);
	if (segments <= 0 && ring(center, radius + (thickness - 1.f) * 0.5f, color, thickness))
		return;
	segments = segments > 0 ? clamp(segments, 3, 512) : 0;
	if (segments)
		path_arc(center, radius - 0.5f, 0.f, pi * 2.f * ((float)segments - 1.f) / (float)segments, segments - 1);
	else {
		arc(center, radius - 0.5f, 0, around);
		path.pop_back(); // it's where it began
	}
	stroke(color, thickness, true);
}

void t_drawlist::fill_circle(const t_vec2& center, float radius, t_rgba color, int segments) {
	if (invisible(color) || radius < 0.5f || segments <= 0 && ring(center, radius, color, 0.f))
		return;
	segments = segments > 0 ? clamp(segments, 3, 512) : 0;
	if (segments)
		path_arc(center, radius, 0.f, pi * 2.f * ((float)segments - 1.f) / (float)segments, segments - 1);
	else {
		arc(center, radius, 0, around);
		path.pop_back();
	}
	fill_path(color);
}

// texture coordinates that no picture has, for what the renderer's shader draws without one. see drawing.hlsl
static constexpr float plain_uv = -2048.f; // on x, only the color
static constexpr float round_uv = -1024.f; // on x, see round()
static constexpr float round_step = 8.f;   // on y, times twice the thickness in eighths of a pixel, one more for a corner that isn't round

void t_drawlist::fill_rect(const t_vec2& min, const t_vec2& max, t_rgba color, float rounding, int corners) {
	if (invisible(color))
		return;
	if (rounding < 0.5f || corners == corners::none) { // nothing to fade when it's on whole pixels
		const t_vec2 plain = own_shader ? frame.white : t_vec2(plain_uv, 0.f);
		const t_vec2 far_away(30000.f, 30000.f); // no window goes there, and not every gpu can draw something much larger
		quad(clamp(min, -far_away, far_away), clamp(max, -far_away, far_away), plain, plain, color);
		return;
	}
	const float radius = fitting(max - min, rounding, corners);
	if (radius >= 0.5f && round(min, max, radius, color, corners, 0.f))
		return;
	path_rect(min, max, rounding, corners);
	fill_path(color);
}

void t_drawlist::fill_rect(const t_vec2& min, const t_vec2& max, t_rgba top_left, t_rgba top_right, t_rgba bottom_right, t_rgba bottom_left) {
	if (invisible(top_left | top_right | bottom_right | bottom_left))
		return;
	const t_vec2 plain = own_shader ? frame.white : t_vec2(plain_uv, 0.f);
	quad(min, max, plain, plain, top_left);
	t_vertex* const v = vertices.end() - 4;
	v[1].color = top_right;
	v[2].color = bottom_right;
	v[3].color = bottom_left;
}

void t_drawlist::fill_triangle(const t_vec2& a, const t_vec2& b, const t_vec2& c, t_rgba color) {
	const t_vec2 points[] = { a, b, c };
	fill_polygon(points, 3, color);
}

// round corners are worked out by the renderer's shader, see drawing.hlsl: that takes a fraction of the vertices, and they're round
// at any size. what it needs is in the texture coordinate of the vertices: how far a pixel is into the corner, from 0 where it
// begins to 1 at its edge, plus the outline's thickness

bool t_drawlist::round(const t_vec2& min, const t_vec2& max, float radius, t_rgba color, int corners, float thickness) { // thickness 0 is filled, else it goes inwards from there. false when it can't be done like that
	const t_vec2 size = max - min;
	if (own_shader || thickness > 0.f && radius < thickness + 0.5f)
		return false;
	const auto has = [corners](int which) { return (corners & which) != 0; };
	const float out = 0.5f; // the edge fades out over a pixel, half of it is outside
	const float past = (radius + out) / radius, kind = floorf(thickness * 8.f + 0.5f) * 2.f * round_step;
	const t_vec2 lines[4] = { min - t_vec2(out, out), min + t_vec2(radius, radius), max - t_vec2(radius, radius), max + t_vec2(out, out) };
	if (corners == corners::all) {
		if (lines[1].x > lines[2].x || lines[1].y > lines[2].y)
			return false;
		static constexpr t_index quads[] = { 0,1,5,4, 1,2,6,5, 2,3,7,6, 4,5,9,8, 6,7,11,10, 8,9,13,12, 9,10,14,13, 10,11,15,14, 16,17,18,19 }; // the middle is the last one, with vertices of its own: it's only a color
		const bool filled = thickness <= 0.f;
		const int count = filled ? 9 : 8;
		const t_room room = reserve(count * 6, filled ? 20 : 16);
		const float into[4] = { past, 0.f, 0.f, past };
		for (int i = 0; i < 16; i++)
			room.vertices[i] = { t_vec2(lines[i % 4].x, lines[i / 4].y), t_vec2(round_uv + into[i % 4], kind + into[i / 4]), color };
		if (filled)
			for (int i = 0; i < 4; i++)
				room.vertices[16 + i] = { t_vec2(lines[i == 1 || i == 2 ? 2 : 1].x, lines[i / 2 + 1].y), t_vec2(plain_uv, 0.f), color };
		t_index* index = room.indices;
		for (int i = 0; i < count; i++)
			for (const int k : { 0, 1, 2, 0, 2, 3 })
				*index++ = (t_index)(room.first + quads[i * 4 + k]);
		return true;
	}

	// a side without a round corner is a pixel wide, that's enough for it to fade
	const t_vec2 first(has(corners::left) ? radius : 1.f + thickness, has(corners::top) ? radius : 1.f + thickness);
	const t_vec2 last(has(corners::right) ? radius : 1.f + thickness, has(corners::bottom) ? radius : 1.f + thickness);
	if (first.x + last.x > size.x || first.y + last.y > size.y || radius < 1.f + thickness)
		return false;
	const float x[4] = { lines[0].x, min.x + first.x, max.x - last.x, lines[3].x }, y[4] = { lines[0].y, min.y + first.y, max.y - last.y, lines[3].y };
	const t_vec2 in_x[3] = { { past, 1.f - first.x / radius }, { 0.f, 0.f }, { 1.f - last.x / radius, past } }; // at the beginning and the end of each part
	const t_vec2 in_y[3] = { { past, 1.f - first.y / radius }, { 0.f, 0.f }, { 1.f - last.y / radius, past } };
	for (int row = 0; row < 3; row++)
		for (int column = 0; column < 3; column++) {
			if (row == 1 && column == 1 && thickness > 0.f)
				continue;
			const int corner = row == 1 || column == 1 ? 0 : 1 << (column / 2 + row);
			const float base = kind + (corner && !has(corner) ? round_step : 0.f);
			if (row == 1 && column == 1) {
				quad(t_vec2(x[1], y[1]), t_vec2(x[2], y[2]), t_vec2(plain_uv, 0.f), t_vec2(plain_uv, 0.f), color);
				continue;
			}
			const t_vec2 a(round_uv + in_x[column].x, base + in_y[row].x), b(round_uv + in_x[column].y, base + in_y[row].y);
			quad(t_vec2(x[column], y[row]), t_vec2(x[column + 1], y[row + 1]), a, b, color);
		}
	return true;
}

bool t_drawlist::ring(const t_vec2& center, float radius, t_rgba color, float thickness) { // a single quad, its middle is the corners'. thickness 0 is all of it
	if (own_shader || thickness > 0.f && radius < thickness)
		return false;
	const float out = radius + 0.5f, past = out / radius, kind = floorf(thickness * 8.f + 0.5f) * 2.f * round_step;
	quad(center - t_vec2(out, out), center + t_vec2(out, out), t_vec2(round_uv - past, kind - past), t_vec2(round_uv + past, kind + past), color);
	return true;
}

// pictures and text

void t_drawlist::image(t_texture texture, const t_vec2& min, const t_vec2& max, const t_vec2& uv_min, const t_vec2& uv_max, t_rgba color, float rounding, int corners) {
	if (invisible(color))
		return;
	t_vec2 from = uv_min, to = uv_max;
	if (frame.mirrored)
		std::swap(from.x, to.x);
	const bool other = texture != now.texture;
	if (other)
		push_texture(texture);
	if (rounding < 0.5f || corners == corners::none)
		quad(min, max, from, to, color);
	else {
		const int first = vertices.size();
		path_rect(min, max, rounding, corners);
		fill_path(color);
		const t_vec2 size = max - min, lowest = smaller(from, to), highest = larger(from, to);
		const t_vec2 scale(size.x != 0.f ? (to.x - from.x) / size.x : 0.f, size.y != 0.f ? (to.y - from.y) / size.y : 0.f);
		for (int i = first; i < vertices.size(); i++)
			vertices[i].uv = clamp(from + (vertices[i].pos - min) * scale, lowest, highest);
	}
	if (other)
		pop_texture();
}

void t_drawlist::image(t_texture texture, const t_vec2 (&points)[4], const t_vec2 (&uv)[4], t_rgba color) {
	if (invisible(color))
		return;
	const bool other = texture != now.texture;
	if (other)
		push_texture(texture);
	const float left = smaller(smaller(points[0].x, points[1].x), smaller(points[2].x, points[3].x));
	const float right = larger(larger(points[0].x, points[1].x), larger(points[2].x, points[3].x));
	quad(t_vec2(), t_vec2(), t_vec2(), t_vec2(), color);
	t_vertex* const v = vertices.end() - 4;
	for (int i = 0; i < 4; i++) {
		v[i].pos = frame.mirrored ? t_vec2(left + right - points[i].x, points[i].y) : points[i];
		v[i].uv = uv[i];
	}
	if (other)
		pop_texture();
}

void t_drawlist::text(const t_vec2& pos, t_rgba color, const char* text, const char* end, const t_text_style& style) {
	if (!end)
		end = text ? text + strlen(text) : text; // an empty string_view has none
	if (invisible(color) || text == end)
		return;
	const t_typeface* const font = style.font ? style.font : frame.font;
	const float size = style.size > 0.f ? style.size : style.font ? style.font->size : frame.font_size;
	const t_texture texture = resources::fonts::atlas.texture;
	const bool other = texture != now.texture;
	if (other)
		push_texture(texture);
	t_rect cut = clip();
	if (style.clip)
		cut.clip(*style.clip);
	if (frame.mirrored) { // about the middle of the whole pixels it takes, like render::text::size()
		const float left = whole(pos.x), about = left * 2.f + whole(font->measure(text, end, size, style.wrap_width).x + 0.99999f);
		const int first = vertices.size();
		font->draw(this, t_vec2(left, pos.y), color, text, end, size, style.wrap_width, t_rect(about - cut.max.x, cut.min.y, about - cut.min.x, cut.max.y), style.clip != nullptr);
		for (int i = first; i < vertices.size(); i++)
			vertices[i].pos.x = about - vertices[i].pos.x;
	}
	else
		font->draw(this, pos, color, text, end, size, style.wrap_width, cut, style.clip != nullptr);
	if (other)
		pop_texture();
}

// draws, and what's in them

void t_drawlist::new_draw() {
	t_draw next = now;
	next.index = (unsigned int)indices.size();
	draws.push_back(next);
}

void t_drawlist::look_changed() { // of what comes next. there's always a draw for that, it's only when it has something in it that another one is needed
	t_draw& last = draws.back();
	if (last.count > 0) {
		if (!last.looks_like(now))
			new_draw();
		return;
	}
	if (draws.size() > 1) { // back to what the one before it had
		const t_draw& before = draws[draws.size() - 2];
		if (!before.callback && before.looks_like(now) && before.index + before.count == last.index) {
			draws.pop_back();
			return;
		}
	}
	last.clip = now.clip;
	last.texture = now.texture;
	last.vertex = now.vertex;
}

void t_drawlist::push_clip(const t_vec2& min, const t_vec2& max, bool inside) {
	t_rect rect = turn(t_rect(min, max));
	if (inside)
		rect.clip(now.clip);
	if (std::isnan(rect.min.x + rect.min.y + rect.max.x + rect.max.y))
		rect = {};
	rect.max = larger(rect.min, rect.max);
	clips.push_back(rect);
	now.clip = rect;
	look_changed();
}

void t_drawlist::pop_clip() {
	clips.pop_back();
	now.clip = clips.empty() ? frame.window : clips.back();
	look_changed();
}

t_rect t_drawlist::clip() const { return turn(now.clip); }

void t_drawlist::push_texture(t_texture texture) {
	textures.push_back(texture);
	now.texture = texture;
	look_changed();
}

void t_drawlist::pop_texture() {
	textures.pop_back();
	now.texture = textures.empty() ? nullptr : textures.back();
	look_changed();
}

void t_drawlist::callback(t_draw_callback callback, void* data) {
	own_shader = callback != reset_drawing;
	if (draws.back().count > 0)
		new_draw();
	draws.back().callback = callback;
	draws.back().data = data;
	new_draw();
}

t_drawlist::t_room t_drawlist::reserve(int index_count, int vertex_count) {
	if (vertices.size() - (int)now.vertex + vertex_count > most_vertices) { // an index can't be larger, it counts from here on
		now.vertex = (unsigned int)vertices.size();
		look_changed();
	}
	draws.back().count += index_count;
	const int vertex = vertices.size(), index = indices.size();
	vertices.resize(vertex + vertex_count);
	indices.resize(index + index_count);
	return { vertices.data() + vertex, indices.data() + index, (t_index)(vertex - now.vertex) };
}

void t_drawlist::give_back(int index_count, int vertex_count) {
	draws.back().count -= index_count;
	vertices.resize(vertices.size() - vertex_count);
	indices.resize(indices.size() - index_count);
}

void t_drawlist::quad(const t_vec2& min, const t_vec2& max, const t_vec2& uv_min, const t_vec2& uv_max, t_rgba color) {
	const t_room room = reserve(6, 4);
	room.vertices[0] = { min, uv_min, color };
	room.vertices[1] = { t_vec2(max.x, min.y), t_vec2(uv_max.x, uv_min.y), color };
	room.vertices[2] = { max, uv_max, color };
	room.vertices[3] = { t_vec2(min.x, max.y), t_vec2(uv_min.x, uv_max.y), color };
	const t_index first = room.first;
	const t_index corners[] = { first, (t_index)(first + 1), (t_index)(first + 2), first, (t_index)(first + 2), (t_index)(first + 3) };
	memcpy(room.indices, corners, sizeof(corners));
}

void t_drawlist::begin(t_texture texture) {
	vertices.clear();
	indices.clear();
	draws.clear();
	clips.clear();
	textures.clear();
	path.clear();
	own_shader = false;
	now = {};
	now.clip = frame.window;
	now.texture = texture;
	textures.push_back(texture);
	new_draw();
}

void t_drawlist::finish() {
	while (!draws.empty() && draws.back().count == 0 && !draws.back().callback)
		draws.pop_back();
}

void t_drawlist::free() {
	vertices.free();
	indices.free();
	draws.free();
	clips.free();
	textures.free();
	path.free();
}

void t_draw_data::clear() {
	lists.clear();
	vertices = indices = 0;
}

void t_draw_data::add(t_drawlist* list) {
	list->finish();
	if (list->draws.empty())
		return;
	lists.push_back(list);
	vertices += list->vertices.size();
	indices += list->indices.size();
}
