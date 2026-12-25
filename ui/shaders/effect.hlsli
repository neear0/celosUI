#ifndef CELOSUI_EFFECT
#define CELOSUI_EFFECT

// shared by the effect pixel shaders. each one is compiled twice from the same source:
// by fxc for d3d11, and by glslangValidator for vulkan, which defines VULKAN

#ifdef VULKAN
#define vk_location(n) [[vk::location(n)]]
#define effect_texture(name, slot, set) [[vk::binding(0, set)]] Texture2D name
#else
#define vk_location(n)
#define effect_texture(name, slot, set) Texture2D name : register(t##slot)
#endif

struct ps_input { // what ImGui's vertex shader hands over, has to match it on both backends
    float4 pos : SV_POSITION; // pixel center in framebuffer pixels
    vk_location(0) float4 col : COLOR0; // white, every effect multiplies its alpha by col.a so a draw list's vertices can fade it
    vk_location(1) float2 uv : TEXCOORD0;
};

#ifdef VULKAN
#define effect_buffer [[vk::binding(0, 1)]] cbuffer effect_block
#else
#define effect_buffer cbuffer effect_block : register(b0)
#endif

#ifdef EFFECT_MAIN // a shader made of an effect_main(), its generated file defines what it has. see celosui_add_shader()
effect_buffer { // matches celosia::effects::t_inputs, the parameters come after it
    float4 effect_rect; // min x, min y, max x, max y in framebuffer pixels
    float2 size;        // of the shape in pixels
    float2 mouse;       // like uv: 0 to 1 across the shape, further away outside of it. (-10, -10) while it isn't over the window
    float time;         // in seconds, stands still while the window isn't focused
    float rounding;     // of the corners in pixels, they're cut off already
    float hovered;      // 0 to 1, eased, when the shader fills a widget
    float held;         // the same while it's pressed
    float scale;        // of the ui on this display, a line two pixels wide at scale 1 is 2 * scale
    float effect_own_shape; // what's drawn has a shape of its own, see effects::begin()
    float effect_alpha;
    float right_to_left; // 1 in a ui that's laid out from the right. the shader isn't mirrored, lerp(uv.x, 1.0 - uv.x, right_to_left) is for one that begins at a side
    EFFECT_PARAMETERS
};

static float from_edge; // how far the pixel is from the edge of the shape in pixels, negative inside of it

// declares a parameter, celosui_add_shader() reads these and makes the c++ side from them: parameter(type, name, default)
#define parameter(type, name, value)

#elif !defined(EFFECT_NONE) // a shader with its own main(), like the ones in this folder. EFFECT_NONE is for one that's no effect
struct effect_constants { // matches celosia::effects::t_constants
    float4 rect;     // min x, min y, max x, max y in framebuffer pixels
    float4 color_a;
    float4 color_b;
    float4 color_c;
    float4 params;   // x is always the corner rounding in pixels, the rest depends on the effect
};
effect_buffer { effect_constants effect; };
#define effect_rect effect.rect
#endif

// whatever ImGui binds for the draw: the font atlas for most effects, the backdrop copy for blur
effect_texture(source_texture, 0, 0);
SamplerState source_sampler : register(s0);

float rounded_rect_distance(float2 p, float4 rect, float rounding) { // signed distance to the edge, negative inside
    float2 half_size = (rect.zw - rect.xy) * 0.5;
    float2 center = rect.xy + half_size;
    rounding = min(rounding, min(half_size.x, half_size.y));
    float2 q = abs(p - center) - half_size + rounding;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - rounding;
}

float coverage(float distance) { // antialiased edge, one pixel wide
    return saturate(0.5 - distance);
}

float dither(float2 p) { // +-half a step of 8 bit color, breaks up banding in smooth gradients
    return (frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453) - 0.5) / 255.0;
}

#ifndef EFFECT_NONE
float2 local_position(float2 p) { // 0 to 1 across the effect's rect
    return (p - effect_rect.xy) / max(effect_rect.zw - effect_rect.xy, 1.0);
}
#endif

// a picture given to the shader: image(uv), or a parameter(image, photo, none) that's read with photo(uv). uv is 0 to 1 across it
#define effect_picture(name, slot, set) \
    effect_texture(name##_texture, slot, set); \
    float4 name(float2 uv) { return name##_texture.Sample(source_sampler, uv); }

#ifdef EFFECT_BEHIND
effect_texture(behind_texture, 1, 2);
float4 behind(float2 uv) { // what's drawn under the shape, uv 0 to 1 across the shape. it can look past the shape's edges too
    float2 frame;
    behind_texture.GetDimensions(frame.x, frame.y);
    float4 color = behind_texture.SampleLevel(source_sampler, (effect_rect.xy + uv * size) / frame, 0);
    return float4(color.rgb / max(color.a, 0.001), color.a); // the frame holds colors multiplied by their alpha
}
#endif

#endif
