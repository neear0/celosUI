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

static void add(ImDrawList* drawlist, const celosia::effects::t_shader& shader, const celosia::effects::t_constants& c, ImVec2 min, ImVec2 max, ImTextureID texture = nullptr, float reach = 0.f) {
    celosia::effects::commands.push_back({ &shader, c, reach });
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

static ImRect drawn_area(const ImDrawList* list, const ImDrawCmd& command) { // what a draw covers, in units
    ImRect area(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    const ImDrawVert* vertices = list->VtxBuffer.Data + command.VtxOffset;
    const ImDrawIdx* indices = list->IdxBuffer.Data + command.IdxOffset;
    for (unsigned int i = 0; i < command.ElemCount; i++)
        area.Add(vertices[indices[i]].pos);
    area.ClipWithFull(ImRect(command.ClipRect));
    return area;
}

// only the part of the frame a glass looks at is copied. a copy interrupts drawing, so glass shares one with the glass
// before it when nothing was drawn since where it looks, the picture stays exactly the same
void celosia::effects::prepare(const ImDrawData* data) {
    bool any = false;
    for (t_command& command : commands) {
        command.copy = ImRect();
        any |= command.shader->backdrop;
    }
    if (!any)
        return;

    static ImVector<ImRect> drawn; // since the copy, in framebuffer pixels
    drawn.resize(0);
    t_command* copier = nullptr;   // the effect the copy comes before
    const ImRect frame(ImVec2(0.f, 0.f), data->DisplaySize * data->FramebufferScale);
    for (int n = 0; n < data->CmdListsCount; n++) {
        const ImDrawList* list = data->CmdLists[n];
        for (int i = 0; i < list->CmdBuffer.Size; i++) {
            const ImDrawCmd& command = list->CmdBuffer[i];
            if (!command.UserCallback) {
                if (copier && command.ElemCount > 0) {
                    ImRect area = drawn_area(list, command);
                    area.Min *= data->FramebufferScale;
                    area.Max *= data->FramebufferScale;
                    drawn.push_back(area);
                }
                continue;
            }
            if (command.UserCallback != platform::draw_effect || i + 1 >= list->CmdBuffer.Size)
                continue;
            t_command& effect = commands[(size_t)(intptr_t)command.UserCallbackData];
            if (!effect.shader->backdrop)
                continue;

            const ImRect area = drawn_area(list, list->CmdBuffer[i + 1]); // the shape, it's the next draw
            if (area.GetWidth() <= 0.f || area.GetHeight() <= 0.f)
                continue;
            ImRect needed = frame;
            if (effect.reach < FLT_MAX) {
                needed = ImRect(area.Min * data->FramebufferScale, area.Max * data->FramebufferScale);
                needed.Expand(effect.reach + 2.f); // and what linear filtering touches
                needed.Min = ImFloor(needed.Min);
                needed.Max = ImFloor(needed.Max + ImVec2(1.f, 1.f));
                needed.ClipWithFull(frame);
            }
            bool share = copier != nullptr;
            for (int k = 0; share && k < drawn.Size; k++)
                share = !drawn[k].Overlaps(needed);
            if (share)
                copier->copy.Add(needed);
            else {
                effect.copy = needed;
                copier = &effect;
                drawn.resize(0);
            }
        }
    }
}

void celosia::effects::draw(ImDrawList* drawlist, const t_shader& shader, ImVec2 min, ImVec2 max, t_constants c) {
    c.rect = constants(min, max, 0.f).rect;
    c.params.x = to_pixels(c.params.x);
    const ImTextureID backdrop = shader.backdrop ? platform::backdrop_texture() : nullptr;
    if (shader.backdrop && !backdrop) // the renderer can't copy the frame
        return;
    add(drawlist, shader, c, min, max, backdrop, FLT_MAX); // it may read anywhere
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
    add(drawlist, shaders::blur, c, min, max, backdrop, c.params.y);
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
