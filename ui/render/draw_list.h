#pragma once

#include "../basics.h"
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <type_traits>
#include <utility>
#include <vector>

// what everything is drawn into: shapes, pictures and text as triangles, which the renderer draws in the order they were added.
// each surface has a list of its own, core::drawlist() is the one being filled. colors are premade t_rgba or a t_color,
// positions like the widgets'
//   core::drawlist()->fill_rect(min, max, t_color(40, 40, 40), 8.f);
//   core::drawlist()->circle(center, 20.f, white, 2.f);

namespace celosia {
	// like a vector, but what's new in it isn't filled in, it's written right after. it keeps its memory until free()
	template<class T> struct t_buffer {
		static_assert(std::is_trivially_copyable_v<T>);
		t_buffer() = default;
		t_buffer(t_buffer&& other) noexcept { swap(other); }
		t_buffer& operator=(t_buffer&& other) noexcept { swap(other); return *this; }
		~t_buffer() { std::free((void*)first); }

		T* data() { return first; }
		const T* data() const { return first; }
		int size() const { return used; }
		bool empty() const { return used == 0; }
		bool has_memory() const { return room > 0; }
		T* begin() { return first; }
		T* end() { return first + used; }
		const T* begin() const { return first; }
		const T* end() const { return first + used; }
		T& operator[](int i) { assert(i >= 0 && i < used); return first[i]; }
		const T& operator[](int i) const { assert(i >= 0 && i < used); return first[i]; }
		T& back() { return (*this)[used - 1]; }
		const T& back() const { return (*this)[used - 1]; }

		void resize(int size) {
			if (size > room)
				grow(size);
			used = size;
		}
		void push_back(T value) { // a copy, it may be one that's in here
			resize(used + 1);
			first[used - 1] = value;
		}
		void pop_back() { used--; }
		void clear() { used = 0; }
		void free() {
			std::free((void*)first);
			first = nullptr;
			used = room = 0;
		}
		void swap(t_buffer& other) noexcept {
			std::swap(first, other.first);
			std::swap(used, other.used);
			std::swap(room, other.room);
		}
	private:
		T* first = nullptr;
		int used = 0, room = 0;

		void grow(int size) {
			const int more = room ? room + room / 2 : 8;
			room = size > more ? size : more;
			first = (T*)std::realloc((void*)first, (size_t)room * sizeof(T));
			assert(first);
		}
	};

	struct t_vertex {
		t_vec2 pos, uv;
		t_rgba color = 0;
	};
	using t_index = uint16_t; // from the draw's first vertex on

	struct t_draw;
	using t_draw_callback = void (*)(const t_drawlist* list, const t_draw* draw);
	struct t_draw { // triangles in a row with the same texture and clip rect. or a callback, the renderer calls it when it gets there
		t_rect clip;
		t_texture texture = nullptr;
		unsigned int vertex = 0;           // the list's vertex its indices count from
		unsigned int index = 0, count = 0; // its indices, three for each triangle
		t_draw_callback callback = nullptr;
		void* data = nullptr;              // for the callback

		bool looks_like(const t_draw& other) const { return clip == other.clip && texture == other.texture && vertex == other.vertex; }
	};
	void reset_drawing(const t_drawlist*, const t_draw*); // the callback that goes back to the renderer's own shader and state, for after one that changed them. it's never called, renderers know it

	namespace corners { // which ones are rounded
		enum : int { none = 0, top_left = 1, top_right = 2, bottom_left = 4, bottom_right = 8, top = 3, bottom = 12, left = 5, right = 10, all = 15 };
	}

	struct t_text_style {
		const t_typeface* font = nullptr; // null is the current one
		float size = 0.f;                 // 0 is the font's own, others are scaled from that
		float wrap_width = 0.f;           // lines break there, 0 is never
		const t_rect* clip = nullptr;     // letters are cut off at it one by one, which is cheaper than a clip rect of its own
	};

	// texture coordinates that no picture has, for what the renderer's shader draws without one. see shaders/drawing.hlsl
	inline constexpr float plain_uv = -2048.f; // on x, only the color
	inline constexpr float round_uv = -1024.f; // on x, see round()
	inline constexpr float round_step = 8.f;   // on y, times twice the thickness in eighths of a pixel, one more for a corner that isn't round

	inline constexpr int widest_line = 63; // thicker ones, and ones that aren't whole pixels, are made of more triangles

	struct t_draw_frame { // what all lists need to know of the frame, core::new_frame() says it
		const t_typeface* font = nullptr;
		float font_size = 0.f;
		t_vec2 white;                 // in the fonts' texture
		const t_vec4* lines = nullptr; // and lines of every width there, up to widest_line
		t_rect window;
		// the whole frame is mirrored once it's finished, in a ui from the right
		bool mirrored = false;   // text and pictures are made mirrored then, each about its own middle, so they end up the right way round
		bool turned = false;     // in a core::from_left, whose end mirrors what was drawn in it. clip rects are mirrored as they come in, so what doesn't change them stays in the same draw
		float turned_about = 0.f; // x becomes turned_about - x there
	};

	struct t_drawlist {
		t_buffer<t_vertex> vertices;
		t_buffer<t_index> indices;
		t_buffer<t_draw> draws;

		// outlines are in the middle of the edge, half a pixel in from it. thickness 1 is a pixel
		void line(const t_vec2& a, const t_vec2& b, t_rgba color, float thickness = 1.f);
		void rect(const t_vec2& min, const t_vec2& max, t_rgba color, float rounding = 0.f, float thickness = 1.f, int corners = corners::all);
		void circle(const t_vec2& center, float radius, t_rgba color, float thickness = 1.f, int segments = 0); // 0 segments are as many as it takes to look round
		void polyline(const t_vec2* points, int count, t_rgba color, float thickness = 1.f, bool closed = false);

		void fill_rect(const t_vec2& min, const t_vec2& max, t_rgba color, float rounding = 0.f, int corners = corners::all);
		void fill_rect(const t_vec2& min, const t_vec2& max, t_rgba top_left, t_rgba top_right, t_rgba bottom_right, t_rgba bottom_left);
		void fill_circle(const t_vec2& center, float radius, t_rgba color, int segments = 0);
		void fill_triangle(const t_vec2& a, const t_vec2& b, const t_vec2& c, t_rgba color);
		void fill_polygon(const t_vec2* points, int count, t_rgba color); // convex, its points clockwise

		void image(t_texture texture, const t_vec2& min, const t_vec2& max, const t_vec2& uv_min = { 0.f, 0.f }, const t_vec2& uv_max = { 1.f, 1.f }, t_rgba color = white, float rounding = 0.f, int corners = corners::all);
		void image(t_texture texture, const t_vec2 (&points)[4], const t_vec2 (&uv)[4], t_rgba color = white);
		void text(const t_vec2& pos, t_rgba color, const char* text, const char* end = nullptr, const t_text_style& style = {});

		// a shape point by point, stroke() and fill_path() draw it and begin a new one
		void path_to(const t_vec2& point) { path.push_back(point); }
		void path_arc(const t_vec2& center, float radius, float from, float to, int segments = 0); // angles, 0 is right and pi / 2 down
		void path_rect(const t_vec2& min, const t_vec2& max, float rounding = 0.f, int corners = corners::all);
		void path_curve(const t_vec2& b, const t_vec2& c, const t_vec2& to, int segments = 0); // bezier, from the last point on
		void stroke(t_rgba color, float thickness = 1.f, bool closed = false);
		void fill_path(t_rgba color);

		void push_clip(const t_vec2& min, const t_vec2& max, bool inside = false); // inside: of the one before too
		void pop_clip();
		t_rect clip() const;
		void push_texture(t_texture texture); // for triangles of your own, text() and image() do it by themselves
		void pop_texture();
		void callback(t_draw_callback callback, void* data = nullptr);

		// triangles of your own: room for that many, they have to be written before anything else is drawn
		struct t_room {
			t_vertex* vertices;
			t_index* indices;
			t_index first; // what an index to the first of the vertices is
		};
		t_room reserve(int index_count, int vertex_count);
		void give_back(int index_count, int vertex_count); // the last ones of it that weren't needed
		void quad(const t_vec2& min, const t_vec2& max, const t_vec2& uv_min, const t_vec2& uv_max, t_rgba color); // with the texture there is
		t_vec2 white_pixel() const { return frame.white; } // the uv for a plain color

		void begin(t_texture texture); // empties it for a new frame
		void finish();                 // takes away a draw with nothing in it
		void free();                   // its memory

		static inline t_draw_frame frame;

		// dear imgui's names, for code that was written with them. flags are its ImDrawFlags
		static int corners_of(int flags) { return flags & 0x1F0 ? flags >> 4 & corners::all : corners::all; }
		void AddLine(const t_vec2& a, const t_vec2& b, t_rgba color, float thickness = 1.f) { line(a, b, color, thickness); }
		void AddRect(const t_vec2& min, const t_vec2& max, t_rgba color, float rounding = 0.f, int flags = 0, float thickness = 1.f) { rect(min, max, color, rounding, thickness, corners_of(flags)); }
		void AddRectFilled(const t_vec2& min, const t_vec2& max, t_rgba color, float rounding = 0.f, int flags = 0) { fill_rect(min, max, color, rounding, corners_of(flags)); }
		void AddRectFilledMultiColor(const t_vec2& min, const t_vec2& max, t_rgba a, t_rgba b, t_rgba c, t_rgba d) { fill_rect(min, max, a, b, c, d); }
		void AddCircle(const t_vec2& center, float radius, t_rgba color, int segments = 0, float thickness = 1.f) { circle(center, radius, color, thickness, segments); }
		void AddCircleFilled(const t_vec2& center, float radius, t_rgba color, int segments = 0) { fill_circle(center, radius, color, segments); }
		void AddTriangle(const t_vec2& a, const t_vec2& b, const t_vec2& c, t_rgba color, float thickness = 1.f) { const t_vec2 points[] = { a, b, c }; polyline(points, 3, color, thickness, true); }
		void AddTriangleFilled(const t_vec2& a, const t_vec2& b, const t_vec2& c, t_rgba color) { fill_triangle(a, b, c, color); }
		void AddQuad(const t_vec2& a, const t_vec2& b, const t_vec2& c, const t_vec2& d, t_rgba color, float thickness = 1.f) { const t_vec2 points[] = { a, b, c, d }; polyline(points, 4, color, thickness, true); }
		void AddQuadFilled(const t_vec2& a, const t_vec2& b, const t_vec2& c, const t_vec2& d, t_rgba color) { const t_vec2 points[] = { a, b, c, d }; fill_polygon(points, 4, color); }
		void AddPolyline(const t_vec2* points, int count, t_rgba color, int flags, float thickness) { polyline(points, count, color, thickness, flags & 1); }
		void AddConvexPolyFilled(const t_vec2* points, int count, t_rgba color) { fill_polygon(points, count, color); }
		void AddBezierCubic(const t_vec2& a, const t_vec2& b, const t_vec2& c, const t_vec2& d, t_rgba color, float thickness, int segments = 0) { path_to(a); path_curve(b, c, d, segments); stroke(color, thickness); }
		void AddText(const t_vec2& pos, t_rgba color, const char* text, const char* end = nullptr) { this->text(pos, color, text, end); }
		void AddText(const t_typeface* font, float size, const t_vec2& pos, t_rgba color, const char* text, const char* end = nullptr, float wrap_width = 0.f, const t_vec4* clip = nullptr) {
			const t_rect cut = clip ? t_rect(*clip) : t_rect();
			this->text(pos, color, text, end, { font, size, wrap_width, clip ? &cut : nullptr });
		}
		void AddImage(t_texture texture, const t_vec2& min, const t_vec2& max, const t_vec2& uv_min = { 0.f, 0.f }, const t_vec2& uv_max = { 1.f, 1.f }, t_rgba color = white) { image(texture, min, max, uv_min, uv_max, color); }
		void AddImageRounded(t_texture texture, const t_vec2& min, const t_vec2& max, const t_vec2& uv_min, const t_vec2& uv_max, t_rgba color, float rounding, int flags = 0) { image(texture, min, max, uv_min, uv_max, color, rounding, corners_of(flags)); }
		void PathClear() { path.clear(); }
		void PathLineTo(const t_vec2& point) { path_to(point); }
		void PathArcTo(const t_vec2& center, float radius, float from, float to, int segments = 0) { path_arc(center, radius, from, to, segments); }
		void PathArcToFast(const t_vec2& center, float radius, int from, int to) { path_arc(center, radius, from * pi / 6.f, to * pi / 6.f); }
		void PathRect(const t_vec2& min, const t_vec2& max, float rounding = 0.f, int flags = 0) { path_rect(min, max, rounding, corners_of(flags)); }
		void PathBezierCubicCurveTo(const t_vec2& b, const t_vec2& c, const t_vec2& d, int segments = 0) { path_curve(b, c, d, segments); }
		void PathStroke(t_rgba color, int flags = 0, float thickness = 1.f) { stroke(color, thickness, flags & 1); }
		void PathFillConvex(t_rgba color) { fill_path(color); }
		void PushClipRect(const t_vec2& min, const t_vec2& max, bool inside = false) { push_clip(min, max, inside); }
		void PopClipRect() { pop_clip(); }
		t_vec2 GetClipRectMin() const { return clip().min; }
		t_vec2 GetClipRectMax() const { return clip().max; }
		void PushTextureID(t_texture texture) { push_texture(texture); }
		void PopTextureID() { pop_texture(); }
		void AddCallback(t_draw_callback callback, void* data) { this->callback(callback, data); }

	private:
		t_draw now; // what's drawn next goes with: its clip, texture and vertex
		t_buffer<t_rect> clips;
		t_buffer<t_texture> textures;
		t_buffer<t_vec2> path;
		bool own_shader = false; // what's drawn now isn't drawn by the renderer's own, which knows about round()

		bool ring(const t_vec2& center, float radius, t_rgba color, float thickness);
		bool round(const t_vec2& min, const t_vec2& max, float radius, t_rgba color, int corners, float thickness);
		void new_draw();
		void look_changed();
		void arc(const t_vec2& center, float radius, int from, int to);
		t_rect turn(const t_rect& r) const { return frame.turned ? t_rect(frame.turned_about - r.max.x, r.min.y, frame.turned_about - r.min.x, r.max.y) : r; } // there and back
	};

	struct t_draw_data { // a finished frame
		std::vector<t_drawlist*> lists; // in the order they're drawn, only ones with something in them
		t_vec2 size;        // of the window
		t_vec2 scale;       // a framebuffer pixel for each unit of that, or more
		int vertices = 0, indices = 0; // in all of them

		void clear();
		void add(t_drawlist* list);
	};
}
