#pragma once

// shaders. each one is a draw list callback that swaps in its shader, so it lands in order between the draw list's own draws.
// one of your own is a .hlsl file and a line of cmake, see cmake/celosui_add_shader.cmake and the README
namespace celosia::effects {
	enum e_uses { // what a shader reads, celosui_add_shader() finds out
		uses_time = 1,     // it moves by itself
		uses_mouse = 2,
		uses_image = 4,    // pictures given to it
		uses_backdrop = 8, // what's drawn under it. it works out the final pixel itself instead of being blended
	};

	struct t_fill;
	struct t_reload { // how to compile a shader again while running, only in debug builds
		const char* const* files; // the shader's own and what it includes, they're watched
		int count;
		const char* command;      // compiles <output>.hlsl to <output>, with @output@ where that goes
		const char* output;
	};

	enum e_parameter { parameter_float, parameter_float2, parameter_float4, parameter_int, parameter_bool, parameter_color, parameter_pixels, parameter_image };
	struct t_parameter { // a member of the struct celosui_add_shader() makes of a shader
		const char* name;
		e_parameter type;
		size_t at; // in the struct
		const char* comment; // in the shader, empty in a release build
		size_t size() const;
		bool same(const void* a, const void* b) const; // two of its values, by where they are
	};
#ifdef CELOSUI_SHADER_RELOAD
#define CELOSUI_COMMENT(text) text
#else
#define CELOSUI_COMMENT(text) ""
#endif

	// a shader compiled into the binary, it registers itself before main() runs. the renderers make theirs from the list
	struct t_shader {
		const char* name;
		const void* code;  // for the renderer it was built for, d3d11's or vulkan's
		size_t size;
		mutable int uses;  // e_uses. a reloaded shader may use more than it did
		mutable int reloaded = 0; // how often its file was changed while running
		t_fill (*make)();  // with the default parameters, null for one with its own main()
		const t_reload* reload;
		mutable std::span<const t_parameter> parameters; // in their order. of a reloaded one what its file has by now
		int index;         // in all()

		t_shader(const char* name, const void* code, size_t size, int uses = 0, t_fill (*make)() = nullptr, const t_reload* reload = nullptr, std::span<const t_parameter> parameters = {});
		t_shader(const t_shader&) = delete;
	};
	const std::vector<const t_shader*>& all();
	const t_shader* find(std::string_view name); // null when there's none by that name

	namespace theme { // the theme's colors for a shader's parameters. given as they are, effects::theme::accent, they follow the theme
		t_color accent();
		t_color accent_end(); // the other end of the accent's gradient, on the groupbox titles
		t_color background();
		t_color own(); // what the shape has without the shader, see t_shape. of a button that's the color it's filled with right now, eased when the mouse is on it
		t_color panel();
		t_color text();
		inline constexpr struct { const char* name; t_color (*color)(); } all[] = { { "accent", accent }, { "accent_end", accent_end }, { "background", background }, { "own", own }, { "panel", panel }, { "text", text } };
	}

	struct t_tint { // a color, or one of the theme's that's looked up when it's drawn
		t_vec4 value;
		t_color (*from)() = nullptr;
		t_tint() {}
		t_tint(const t_color& color) : value(color.value) {}
		t_tint(const t_vec4& color) : value(color) {}
		t_tint(t_rgba color) : value(t_color(color).value) {}
		t_tint(t_color (*from)()) : from(from) {}
		t_vec4 get() const { return from ? from().value : value; }
	};

	// for the structs celosui_add_shader() makes, they put their parameters into the shader's constants with these
	inline void put(float* out, float value) { *out = value; }
	inline void put(float* out, int value) { memcpy(out, &value, sizeof(value)); }
	inline void put(float* out, bool value) { put(out, value ? 1 : 0); }
	inline void put(float* out, const t_vec2& value) { memcpy(out, &value, sizeof(value)); }
	inline void put(float* out, const t_vec4& value) { memcpy(out, &value, sizeof(value)); }
	inline void put(float* out, const t_tint& value) { put(out, value.get()); }
	float to_pixels(float size); // framebuffer pixels from units of the ui

	inline constexpr int max_textures = 2; // a shader's pictures and what's behind it together, vulkan doesn't promise room for more

#ifdef CELOSUI_SHADER_RELOAD
#define CELOSUI_FROM const char* file = __builtin_FILE(), int line = __builtin_LINE() // the line of code that calls it
#else
#define CELOSUI_FROM const char* file = nullptr, int line = 0 // a release build doesn't say what the app's files are called
#endif

	// a shader with its parameters, any of the structs in celosia::shaders turns into one. an empty one draws nothing
	struct t_fill {
		static constexpr int max_floats = 256;  // of constants, for all of a shader's
		static constexpr size_t max_look = 512; // bytes, of the struct

		const t_shader* shader = nullptr;
		int floats = 0;
		int images = 0; // how many pictures it takes, it's not drawn unless they're all there
		t_texture image[max_textures] = {};
		float reach = FLT_MAX; // both in pixels at scale 1
		float outside = 0.f;
		float fps = 0.f; // of one that uses the time
		const char* file = nullptr; // where in the app's code it was made, for tools::open()
		int line = 0;
		bool known = false;         // tools::open() has seen it. the app's next one hasn't been
		int version = 0;            // which t_shader::reloaded its parameters are from, see up_to_date()
		void (*write)(const t_fill& fill, float* out) = nullptr;
		alignas(8) unsigned char look[max_look]; // the struct

		t_fill() {}
		t_fill(const t_shader& shader, CELOSUI_FROM) { // with its default parameters
			if (shader.make)
				*this = shader.make(), this->file = file, this->line = line;
		}
		template<class T> requires std::is_same_v<decltype(T::shader), const t_shader>
		t_fill(const T& from, CELOSUI_FROM) : shader(&T::shader), floats(T::floats), file(file), line(line), write([](const t_fill& fill, float* out) { ((const T*)fill.look)->write(out); }) {
			static_assert(std::is_trivially_copyable_v<T> && sizeof(T) <= max_look && T::floats <= max_floats, "the shader has too many parameters");
			memcpy(look, &from, sizeof(T));
			if constexpr (T::images > 0) from.put_images(image);
			images = T::images;
			if constexpr (requires { from.reach; }) reach = from.reach;
			if constexpr (requires { from.outside; }) outside = from.outside;
			if constexpr (requires { from.fps; }) fps = from.fps;
		}
		explicit operator bool() const { return shader != nullptr; }
		bool has_edge() const; // it draws around its shape, a widget leaves out its own border and glow then
	};
#undef CELOSUI_FROM

	// a shader that was changed while the app runs may have other parameters than the program was built with
	const t_fill& converted(const t_fill& fill); // the same with the ones its file has now, up to the next call
	inline const t_fill& up_to_date(const t_fill& fill) { return fill.shader && fill.version != fill.shader->reloaded ? converted(fill) : fill; }
	void look_changed(t_fill& fill); // what's in its struct, some of that it has twice
	bool same(const t_fill& a, const t_fill& b); // the same shader with the same parameters, wherever they're from

	// its parameters by their names and as text, for settings and files: "0.5", "true", "1 2", a color is "#3CAAAA" or one of the
	// theme's like "accent", a picture is what resources::images has it as
	std::string value(const t_fill& fill, std::string_view name);               // empty when it has none by that name
	bool set_value(t_fill& fill, std::string_view name, std::string_view text); // false when it has none by that name, or it can't be that
	std::string as_code(const t_fill& fill); // "shaders::aurora{ .speed = 2.f }", with what isn't the default

	struct t_shape { // what's drawn on, beside where
		float rounding = 0.f; // in units of ui::size
		float hovered = 0.f;  // for the shader, 0 to 1. widgets ease them
		float held = 0.f;
		float alpha = 1.f;
		t_tint color = theme::accent; // theme::own() in the shader's parameters
	};

	// any shader over min-max, false when it can't: there's none, it has no image, or the renderer can't give it what's behind it.
	//   effects::draw(core::drawlist(), min, max, shaders::aurora{ .speed = 2.f }, { .rounding = 8.f });
	bool draw(t_drawlist* drawlist, t_vec2 min, t_vec2 max, const t_fill& fill, const t_shape& shape = {});

	// everything put into the draw list between these two gets its color from the shader, and keeps its own shape: text, icons,
	// circles, lines. the shader spreads over min-max. begin() returns false when it can't, they have their own color then
	//   effects::begin(core::drawlist(), center - half, center + half, shaders::aurora{});
	//   core::drawlist()->circle(center, radius, t_color(255, 255, 255), 6.f);
	//   effects::end(core::drawlist());
	bool begin(t_drawlist* drawlist, t_vec2 min, t_vec2 max, const t_fill& fill, const t_shape& shape = {});
	void end(t_drawlist* drawlist);

	// positions, rounding and radius are in units of ui::size like the rest of the draw list
	void gradient(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color a, t_color b, float rounding = 0.f, float angle = 0.f, float speed = 0.f); // a to b along angle (radians), speed > 0 slides it back and forth
	void glow(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color color, float rounding = 0.f, float radius = 12.f); // around min-max, nothing inside it, draw it before the item
	void blur(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color tint, float rounding = 0.f, float radius = 10.f); // frosted glass over what's already drawn there, tint alpha is how much tint
	void background(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color base, t_color one, t_color two, float rounding = 0.f); // blobs of one and two drifting over base, their alpha is their strength
	void noise(t_drawlist* drawlist, t_vec2 min, t_vec2 max, float strength = 0.05f, float rounding = 0.f, float size = 1.f, bool animated = false); // film grain over what's already drawn, size is how big a grain is, animated changes the pattern 24 times a second

	// what a shader with its own main() gets, effect_constants in shaders/effect.hlsli
	struct t_constants {
		t_vec4 rect;     // min x, min y, max x, max y in framebuffer pixels
		t_vec4 color_a;
		t_vec4 color_b;
		t_vec4 color_c;
		t_vec4 params;   // x is the corner rounding in pixels, the rest depends on the effect
	};
	// constants gets its rect filled in, colors and params are the shader's own. params.x is the rounding and it's in units
	// of ui::size, the rest goes to the shader as it is
	void draw(t_drawlist* drawlist, const t_shader& shader, t_vec2 min, t_vec2 max, t_constants constants = {});

	// and what one with an effect_main() gets, the parameters come after it
	struct t_inputs {
		t_vec4 rect;
		t_vec2 size, mouse;
		float time, rounding, hovered, held, scale;
		float own_shape; // 1 for what's between begin() and end()
		float alpha;
		float right_to_left; // 1 when it is, see core::mirrored()
	};

	struct t_command {
		const t_shader* shader;
		int first, floats;  // its constants in effects::constants
		t_texture textures[max_textures] = {}; // beside the one of the draw: what's behind it, then its pictures
		float reach = 0.f;  // for a shader reading the backdrop: how many framebuffer pixels past its shape it looks
		int level = 0;      // for the blur: which of the backdrop's levels it reads the blurred frame from
		int copy = -1;      // the one of core::drawing::copies that has to be made before it. -1: the backdrop has what it needs
	};
	// gradients, glows and film grain are drawn by the shader that draws everything else too (shaders/drawing.hlsl), so they
	// don't interrupt a draw. it finds one's constants by the vertices' texture coordinate, x is batched_uv + where it is in batch
	struct t_batched {
		t_vec4 rect;     // like t_constants
		t_vec4 color_a;
		t_vec4 color_b;
		t_vec4 params;
	};
	inline constexpr int max_batched = 256;       // in a frame, as much as every renderer can look into at once. more are drawn with their own shader
	inline constexpr float batched_uv = 65536.f;
	inline std::vector<t_batched> batch;          // this frame's
	struct t_quad { const t_drawlist* list; int vertex; };
	inline std::vector<t_quad> batch_quads;       // where each one's four vertices are
	inline double time = 0.0; // seconds the shaders have been moving, it stands still while the window isn't focused
	// the background and the sliding titles move this often a second, whatever the display does. they're so slow that a fifth of the
	// pixels change from one to the next, by one step of their 8 bits, so more often looks the same. the window rests in between
	inline constexpr float slow_fps = 15.f;
	inline std::vector<t_command> commands; // this frame's effects, the callbacks refer to them by index
	inline std::vector<float> constants;    // of all of them
	struct t_moving { bool batched; int at; }; // a time, by where it is: which float of batch or of constants
	inline std::vector<t_moving> moving;    // all of this frame's. a frame where nothing else changed leaves the window idle, see ui::show()

	// for tools::open()
	inline void (*watch)(const t_shader& shader, const t_fill* fill, const t_rect& place) = nullptr; // is told about each one that's drawn and where in the window. one with its own main() has no fill. every window has its own
	inline const t_fill& (*instead)(const t_fill& fill) = nullptr; // what's drawn in its place
	inline float time_speed = 1.f; // 0 lets everything stand still, every window has its own

	// for render::t_copy, what was in some frame once more and somewhere else. by: in framebuffer pixels
	void begin_again(t_drawlist* drawlist, const t_command& command, const float* constants, t_vec2 by); // what's put into the draw list up to end_again() is drawn by it
	void end_again(t_drawlist* drawlist);
	int batch_again(const t_drawlist* drawlist, int vertex, const t_batched& one, t_vec2 by); // where it is in the batch now, -1 when there's no room left in it

	void new_frame(); // forgets last frame's effects, called by ui::begin()
	void mirror(int constants_from, int batched_from, float about); // where those from there on are, x becomes about - x. for a ui from the right
	int backdrop_levels(int width, int height); // how many the backdrop has, each half as big as the one before it
	void reload_changed(); // compiles the shaders whose file was saved again and swaps them in, new_frame() calls it in debug builds (CELOSUI_SHADER_RELOAD)

	struct t_mistake { // in one that was saved, up to when it's right again. the window has the last version that worked, and a toast that says so
		const t_shader* shader;
		std::string file;  // the path of the one it's in
		int line = 0;      // 0 when nothing says where it is
		std::string text;  // the first one, in the compiler's words
		std::string code;  // the lines around it
		int first = 1;     // the number of the first one of those
	};
	inline std::vector<t_mistake> mistakes; // one for each shader that has any
}

// shaders in place of the colors the widgets fill themselves with. empty, the default, keeps the color.
//   style::fills::button = shaders::aurora{};                         every button. a theme can have them too, see themes::t_fills
//   style::scoped look(style::fills::button, shaders::aurora{});      those up to the end of the scope
namespace celosia::style::fills {
	inline effects::t_fill window;   // render::background()
	inline effects::t_fill panel;    // the groupboxes, the titlebar and render::panel()
	inline effects::t_fill popup;
	inline effects::t_fill title;    // of a groupbox, with the full title style
	inline effects::t_fill button;
	inline effects::t_fill tab;      // held is 1 for the active one
	inline effects::t_fill frame;    // of combo() and segmented()
	inline effects::t_fill accent;   // what's filled in the accent: a toggle that's on, a slider up to its knob, the picked segment
}
