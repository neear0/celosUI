#include "../ui.h"

// the backend independent half of the effects: fills in the shader constants and puts each effect into the draw list as
// callback (switch to the effect's shader) -> geometry covering the effect -> callback (back to ImGui's shader).
// the renderer half is platform::draw_effect() in win32/effects_d3d11.cpp and glfw/effects_vulkan.cpp

namespace celosia::effects::shaders { // from shaders/*.hlsl, see celosui_add_shader()
    extern const t_shader gradient, glow, blur, background, noise;
}

static std::vector<const celosia::effects::t_shader*>& registered() { // shaders register from static constructors, this is made with the first one
    static std::vector<const celosia::effects::t_shader*> list;
    return list;
}

celosia::effects::t_shader::t_shader(const char* name, const void* code, size_t size, bool backdrop)
    : name(name), code(code), size(size), backdrop(backdrop), index((int)registered().size()) {
    registered().push_back(this);
}

const std::vector<const celosia::effects::t_shader*>& celosia::effects::all() { return registered(); }

const celosia::effects::t_shader* celosia::effects::find(std::string_view name) {
    for (const t_shader* shader : registered())
        if (name == shader->name)
            return shader;
    return nullptr;
}

static ImVec2 to_framebuffer(ImVec2 p) { // the shaders work in framebuffer pixels
    return ImVec2(p.x * celosia::ui::framebuffer_scale.x, p.y * celosia::ui::framebuffer_scale.y);
}

static float to_pixels(float size) {
    return size * celosia::ui::framebuffer_scale.x;
}

static celosia::effects::t_constants constants(ImVec2 min, ImVec2 max, float rounding) {
    celosia::effects::t_constants c = {};
    const ImVec2 a = to_framebuffer(min), b = to_framebuffer(max);
    c.rect = ImVec4(a.x, a.y, b.x, b.y);
    c.params.x = to_pixels(rounding);
    return c;
}

static void add(ImDrawList* drawlist, const celosia::effects::t_shader& shader, const celosia::effects::t_constants& c, ImVec2 min, ImVec2 max, ImTextureID texture = nullptr) {
    celosia::effects::commands.push_back({ &shader, c });
    drawlist->AddCallback(celosia::platform::draw_effect, (void*)(intptr_t)(celosia::effects::commands.size() - 1));
    if (texture)
        drawlist->AddImage(texture, min, max); // the renderer binds the texture of the draw, so the blur gets its backdrop
    else
        drawlist->AddRectFilled(min, max, IM_COL32_WHITE);
    drawlist->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

void celosia::effects::new_frame() {
    commands.clear();
    if (input::focused())
        time += ui::delta_time;
}

void celosia::effects::draw(ImDrawList* drawlist, const t_shader& shader, ImVec2 min, ImVec2 max, t_constants c) {
    c.rect = constants(min, max, 0.f).rect;
    c.params.x = to_pixels(c.params.x);
    const ImTextureID backdrop = shader.backdrop ? platform::backdrop_texture() : nullptr;
    if (shader.backdrop && !backdrop) // the renderer can't copy the frame
        return;
    add(drawlist, shader, c, min, max, backdrop);
}

void celosia::effects::gradient(ImDrawList* drawlist, ImVec2 min, ImVec2 max, ImColor a, ImColor b, float rounding, float angle, float speed) {
    t_constants c = constants(min, max, rounding);
    c.color_a = a;
    c.color_b = b;
    c.params.y = angle;
    c.params.z = speed;
    c.params.w = speed != 0.f ? (float)fmod(time, 2.0 / fabs(speed)) : 0.f; // starts over after a round, a float would get too coarse after a few days
    add(drawlist, shaders::gradient, c, min, max);
}

void celosia::effects::glow(ImDrawList* drawlist, ImVec2 min, ImVec2 max, ImColor color, float rounding, float radius) {
    t_constants c = constants(min, max, rounding);
    c.color_a = color;
    c.params.y = to_pixels(radius);

    const ImVec2 reach(radius, radius);
    drawlist->PushClipRect(drawlist->GetClipRectMin() - reach, drawlist->GetClipRectMax() + reach); // the glow may spill a little past the clip rect
    add(drawlist, shaders::glow, c, min - reach, max + reach);
    drawlist->PopClipRect();
}

void celosia::effects::blur(ImDrawList* drawlist, ImVec2 min, ImVec2 max, ImColor tint, float rounding, float radius) {
    const ImTextureID backdrop = platform::backdrop_texture();
    if (!backdrop) { // the renderer can't copy the frame, a plain tinted panel instead
        drawlist->AddRectFilled(min, max, tint, rounding);
        return;
    }

    t_constants c = constants(min, max, rounding);
    const ImVec2 framebuffer = to_framebuffer(ui::display_size);
    c.color_a = tint;
    c.params.y = to_pixels(radius);
    c.params.z = 1.f / ImMax(framebuffer.x, 1.f);
    c.params.w = 1.f / ImMax(framebuffer.y, 1.f);
    add(drawlist, shaders::blur, c, min, max, backdrop);
}

void celosia::effects::background(ImDrawList* drawlist, ImVec2 min, ImVec2 max, ImColor base, ImColor one, ImColor two, float rounding) {
    t_constants c = constants(min, max, rounding);
    c.color_a = base;
    c.color_b = one;
    c.color_c = two;
    c.params.w = (float)fmod(time, 2.0 * 3.14159265358979 / 0.015); // when all of the blobs are back where they started, see background.hlsl
    add(drawlist, shaders::background, c, min, max);
}

void celosia::effects::noise(ImDrawList* drawlist, ImVec2 min, ImVec2 max, float strength, float rounding, float size, bool animated) {
    if (strength <= 0.f)
        return;
    t_constants c = constants(min, max, rounding);
    c.params.y = to_pixels(size);
    c.params.z = strength;
    c.params.w = animated ? (float)fmod(floor(time * 24.0), 65536.0) : 0.f; // a new pattern 24 times a second, like film
    add(drawlist, shaders::noise, c, min, max);
}
