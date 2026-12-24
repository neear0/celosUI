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

celosia::effects::t_shader::t_shader(const char* name, const void* code, size_t size, int uses, t_fill (*make)(), const t_reload* reload)
    : name(name), code(code), size(size), uses(uses), make(make), reload(reload), index((int)registered().size()) {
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

float celosia::effects::to_pixels(float size) {
    return size * celosia::ui::framebuffer_scale.x;
}

ImColor celosia::effects::theme::accent() { return style::general::accent; }
ImColor celosia::effects::theme::accent_end() { return style::themes::rgb_accent(style::general::accent); }
ImColor celosia::effects::theme::background() { return style::themes::active.background; }
ImColor celosia::effects::theme::panel() { return style::themes::active.background_darker; }
ImColor celosia::effects::theme::text() { return style::themes::active.text; }

static celosia::effects::t_constants look(ImVec2 min, ImVec2 max, float rounding) {
    celosia::effects::t_constants c = {};
    const ImVec2 a = to_framebuffer(min), b = to_framebuffer(max);
    c.rect = ImVec4(a.x, a.y, b.x, b.y);
    c.params.x = celosia::effects::to_pixels(rounding);
    return c;
}

static constexpr int max_levels = 5; // the frame and up to a sixteenth of it

int celosia::effects::backdrop_levels(int width, int height) {
    int levels = 1;
    while (levels < max_levels && (ImMin(width, height) >> levels) > 0)
        levels++;
    return levels;
}

int celosia::effects::passes(const t_command& command, int width, int height, t_pass (&out)[4]) {
    if (command.soften < 0)
        return 0;
    const int last = ImMin(commands[command.soften].level, backdrop_levels(width, height) - 1);
    for (int level = 1; level <= last; level++) {
        const ImRect& area = level == last ? command.soft : command.copy;
        const int size = 1 << level;
        t_pass& pass = out[level - 1];
        pass.level = level;
        pass.soften = level == last;
        pass.x = (int)area.Min.x / size;
        pass.y = (int)area.Min.y / size;
        pass.w = ImMin(((int)area.Max.x + size - 1) / size, width >> level) - pass.x;
        pass.h = ImMin(((int)area.Max.y + size - 1) / size, height >> level) - pass.y;
        if (pass.w <= 0 || pass.h <= 0) // nothing but the last odd row or column of the frame
            return level - 1;
    }
    return last;
}

static bool goes_on = false;  // something in the frame moves with the time
static double last_time = 0.0; // ui::time of the frame before

// the time for something that moves as often a second as fps, or in every frame without one. the window can rest until it goes on
static double time_at(float fps) {
    using namespace celosia;
    const bool moves = input::focused() && !accessibility::less_motion;
    goes_on |= moves;
    if (fps <= 0.f) {
        if (moves)
            ui::animate();
        return effects::time;
    }
    const double step = floor(effects::time * fps + 0.01); // a wait can be over a bit early
    if (moves)
        ui::animate_in((float)ImMax((step + 1.0) / fps - effects::time, 0.0));
    return step / fps;
}

static std::vector<std::pair<ImDrawList*, int>> open; // the begin()s without an end() yet and their commands, -1 for one that couldn't

static float* add_command(const celosia::effects::t_shader& shader, int floats, float reach) { // returns where its constants go
    using namespace celosia::effects;
    const size_t first = constants.size();
    constants.resize(first + floats, 0.f);
    commands.push_back({ .shader = &shader, .first = (int)first, .floats = floats, .reach = reach });
    return &constants[first];
}

static void start(ImDrawList* drawlist) { // what's put into the draw list from here on is drawn by the last command
    drawlist->AddCallback(celosia::platform::draw_effect, (void*)(intptr_t)(celosia::effects::commands.size() - 1));
}

static void stop(ImDrawList* drawlist) {
    using celosia::effects::commands;
    drawlist->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    for (size_t i = open.size(); i-- > 0;)
        if (open[i].first == drawlist && open[i].second >= 0) { // it was inside of a begin(), which goes on. as another command, the backdrop it needs is another one
            const celosia::effects::t_command again = commands[open[i].second];
            commands.push_back(again);
            start(drawlist);
            return;
        }
}

static void add(ImDrawList* drawlist, const celosia::effects::t_shader& shader, const celosia::effects::t_constants& c, ImVec2 min, ImVec2 max, bool moves = false, ImTextureID texture = nullptr, float reach = 0.f) { // one with its own main(). moves: params.w is a time
    memcpy(add_command(shader, sizeof(c) / sizeof(float), reach), &c, sizeof(c));
    if (moves)
        celosia::effects::moving.push_back({ false, celosia::effects::commands.back().first + (int)(offsetof(celosia::effects::t_constants, params.w) / sizeof(float)) });
    start(drawlist);
    if (texture)
        drawlist->AddImage(texture, min, max); // the renderer binds the texture of the draw, so the blur gets its backdrop
    else
        drawlist->AddRectFilled(min, max, IM_COL32_WHITE);
    stop(drawlist);
}

static bool inside(const ImDrawList* drawlist) { // of a begin()
    for (const auto& [list, command] : open)
        if (list == drawlist && command >= 0)
            return true;
    return false;
}

static void add_plain(ImDrawList* drawlist, ImVec2 min, ImVec2 max, ImColor color, float rounding) { // in place of an effect
    const bool in_shader = inside(drawlist); // it has a color of its own there, like the effect
    if (in_shader)
        drawlist->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    drawlist->AddRectFilled(min, max, color, rounding);
    if (in_shader)
        stop(drawlist);
}

// one of batched.hlsli's, kind is which: 0 gradient, 1 glow, 2 noise. shader is it by itself
static void add_batched(ImDrawList* drawlist, int kind, const celosia::effects::t_shader& shader, const celosia::effects::t_constants& c, ImVec2 min, ImVec2 max, bool moves = false) {
    using namespace celosia::effects;
    if (shader.reloaded || batch.size() >= max_batched || inside(drawlist)) {
        add(drawlist, shader, c, min, max, moves);
        return;
    }
    const ImVec2 uv(batched_uv + (float)batch.size(), (float)kind);
    if (moves)
        moving.push_back({ true, (int)((batch.size() * sizeof(t_batched) + offsetof(t_batched, params.w)) / sizeof(float)) });
    batch.push_back({ c.rect, c.color_a, c.color_b, c.params });
    drawlist->PrimReserve(6, 4);
    drawlist->PrimRectUV(min, max, uv, uv, IM_COL32_WHITE);
}

void celosia::effects::new_frame() {
    commands.clear();
    constants.clear();
    batch.clear();
    batch.reserve(max_batched);
    moving.clear();
    open.clear();
#ifdef CELOSUI_SHADER_RELOAD
    reload_changed();
#endif
    if (input::focused() && !accessibility::less_motion)
        time += goes_on ? ui::time - last_time : ui::delta_time; // while something moves the time goes on during a wait too
    last_time = ui::time;
    goes_on = false;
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

static bool same_blur(const celosia::effects::t_command& a, const celosia::effects::t_command& b) { // one blurred frame does for both
    using celosia::effects::constants;
    constexpr size_t radius = offsetof(celosia::effects::t_constants, params) / sizeof(float) + 1;
    return a.level == b.level && constants[a.first + radius] == constants[b.first + radius];
}

// only the part of the frame a glass looks at is copied. a copy interrupts drawing, so glass shares one with the glass
// before it when nothing was drawn since where it looks, the picture stays exactly the same
void celosia::effects::prepare(const ImDrawData* data, const ImVec2& image) {
    bool any = false;
    for (t_command& command : commands) {
        command.copy = command.soft = ImRect();
        command.soften = -1;
        any |= (command.shader->uses & uses_backdrop) != 0;
    }
    if (!any)
        return;

    static ImVector<ImRect> drawn; // since the copy, in framebuffer pixels
    drawn.resize(0);
    t_command* copier = nullptr;   // the effect the copy comes before
    const ImRect frame(ImVec2(0.f, 0.f), ImMin(data->DisplaySize * data->FramebufferScale, image));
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
            if (!(effect.shader->uses & uses_backdrop))
                continue;

            ImRect area(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX); // up to the next callback, it's what the effect draws
            for (int k = i + 1; k < list->CmdBuffer.Size && !list->CmdBuffer[k].UserCallback; k++)
                if (list->CmdBuffer[k].ElemCount > 0)
                    area.Add(drawn_area(list, list->CmdBuffer[k]));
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
            ImRect soft;
            if (effect.level > 0) { // the shape and what sampling the level reaches past it
                const float margin = (float)(2 << effect.level);
                soft = ImRect(ImFloor(area.Min * data->FramebufferScale - ImVec2(margin, margin)), ImFloor(area.Max * data->FramebufferScale + ImVec2(margin, margin)));
                soft.ClipWithFull(frame);
            }
            bool share = copier != nullptr && (effect.level == 0 || copier->soften < 0 || same_blur(commands[copier->soften], effect));
            for (int k = 0; share && k < drawn.Size; k++)
                share = !drawn[k].Overlaps(needed);
            if (share) {
                copier->copy.Add(needed);
                if (effect.level > 0 && copier->soften >= 0)
                    copier->soft.Add(soft);
            }
            else {
                effect.copy = needed;
                copier = &effect;
                drawn.resize(0);
            }
            if (effect.level > 0 && copier->soften < 0) {
                copier->soften = (int)(&effect - commands.data());
                copier->soft = soft;
            }
        }
    }
}

static bool add_command(const celosia::effects::t_fill& fill, ImVec2 min, ImVec2 max, const celosia::effects::t_shape& shape, bool own_shape) { // false when it can't be drawn
    using namespace celosia;
    using namespace celosia::effects;
    if (!fill)
        return false;
    ImTextureID textures[max_textures] = {};
    int count = 0;
    if (fill.shader->uses & uses_backdrop)
        textures[count++] = platform::backdrop_texture();
    for (int i = 0; i < fill.images && count < max_textures; i++)
        textures[count++] = fill.image[i];
    for (int i = 0; i < count; i++)
        if (!textures[i])
            return false;

    t_inputs in = {};
    const ImVec2 a = to_framebuffer(min), b = to_framebuffer(max);
    in.rect = ImVec4(a.x, a.y, b.x, b.y);
    in.size = b - a;
    const bool moves = (fill.shader->uses & uses_time) != 0;
    if (moves) // only when it's used, a frame with nothing new isn't drawn
        in.time = (float)fmod(time_at(fill.fps), 2.0 * 3.14159265358979 * 2000.0); // a float gets too coarse after a few hours. sin(time * speed) goes on where it was for a speed in steps of 0.0005
    if (fill.shader->uses & uses_mouse) {
        const ImVec2 mouse = input::mouse_pos();
        in.mouse = mouse.x == -FLT_MAX ? ImVec2(-10.f, -10.f) : (mouse - min) / ImMax(max - min, ImVec2(1.f, 1.f));
    }
    in.rounding = to_pixels(shape.rounding);
    in.hovered = shape.hovered;
    in.held = shape.held;
    in.scale = to_pixels(style::scale);
    in.own_shape = own_shape ? 1.f : 0.f;
    in.alpha = shape.alpha * style::opacity;

    float* out = add_command(*fill.shader, fill.floats, fill.reach < FLT_MAX ? to_pixels(fill.reach * style::scale) : FLT_MAX);
    memcpy(commands.back().textures, textures, sizeof(textures));
    memcpy(out, &in, sizeof(in));
    fill.write(fill.look, out);
    if (moves)
        moving.push_back({ false, commands.back().first + (int)(offsetof(t_inputs, time) / sizeof(float)) });
    return true;
}

bool celosia::effects::draw(ImDrawList* drawlist, ImVec2 min, ImVec2 max, const t_fill& fill, const t_shape& shape) {
    if (!add_command(fill, min, max, shape, false))
        return false;
    const float outside = ImMax(fill.outside * style::scale, 0.f);
    if (outside > 0.f) { // it may go past the panel it's in, but not where the panel cuts off the shape itself
        ImVec2 clip_min = drawlist->GetClipRectMin(), clip_max = drawlist->GetClipRectMax();
        if (min.x >= clip_min.x) clip_min.x -= outside;
        if (min.y >= clip_min.y) clip_min.y -= outside;
        if (max.x <= clip_max.x) clip_max.x += outside;
        if (max.y <= clip_max.y) clip_max.y += outside;
        drawlist->PushClipRect(clip_min, clip_max);
    }
    start(drawlist);
    drawlist->AddRectFilled(min - ImVec2(outside, outside), max + ImVec2(outside, outside), IM_COL32_WHITE);
    stop(drawlist);
    if (outside > 0.f)
        drawlist->PopClipRect();
    return true;
}

bool celosia::effects::begin(ImDrawList* drawlist, ImVec2 min, ImVec2 max, const t_fill& fill, const t_shape& shape) {
    const bool can = add_command(fill, min, max, shape, true);
    open.push_back({ drawlist, can ? (int)commands.size() - 1 : -1 });
    if (can)
        start(drawlist);
    return can;
}

void celosia::effects::end(ImDrawList* drawlist) {
    if (open.empty())
        return;
    const bool could = open.back().second >= 0;
    open.pop_back();
    if (could)
        stop(drawlist);
}

void celosia::effects::draw(ImDrawList* drawlist, const t_shader& shader, ImVec2 min, ImVec2 max, t_constants c) {
    c.rect = look(min, max, 0.f).rect;
    c.params.x = to_pixels(c.params.x);
    const bool backdrop = (shader.uses & uses_backdrop) != 0;
    const ImTextureID texture = backdrop ? platform::backdrop_texture() : nullptr;
    if (backdrop && !texture) // the renderer can't copy the frame
        return;
    add(drawlist, shader, c, min, max, false, texture, FLT_MAX); // it may read anywhere
}

void celosia::effects::gradient(ImDrawList* drawlist, ImVec2 min, ImVec2 max, ImColor a, ImColor b, float rounding, float angle, float speed) {
    const float strength = style::themes::active.effects.gradient;
    if (strength <= 0.f)
        return add_plain(drawlist, min, max, a, rounding);
    if (strength < 1.f)
        b = ImLerp(a.Value, b.Value, strength);
    t_constants c = look(min, max, rounding);
    c.color_a = a;
    c.color_b = b;
    c.params.y = angle;
    c.params.z = speed;
    c.params.w = speed != 0.f ? (float)fmod(time_at(slow_fps), 2.0 / fabs(speed)) : 0.f; // starts over after a round, a float would get too coarse after a few days
    add_batched(drawlist, 0, shaders::gradient, c, min, max, speed != 0.f);
}

void celosia::effects::glow(ImDrawList* drawlist, ImVec2 min, ImVec2 max, ImColor color, float rounding, float radius) {
    color.Value.w *= style::themes::active.effects.glow;
    if (color.Value.w <= 0.f)
        return;
    t_constants c = look(min, max, rounding);
    c.color_a = color;
    c.params.y = to_pixels(radius);

    const ImVec2 reach(radius, radius);
    drawlist->PushClipRect(drawlist->GetClipRectMin() - reach, drawlist->GetClipRectMax() + reach); // the glow may spill a little past the clip rect
    add_batched(drawlist, 1, shaders::glow, c, min - reach, max + reach);
    drawlist->PopClipRect();
}

void celosia::effects::blur(ImDrawList* drawlist, ImVec2 min, ImVec2 max, ImColor tint, float rounding, float radius) {
    const ImTextureID backdrop = platform::backdrop_texture();
    tint.Value.w = style::window::glass_alpha(tint.Value.w);
    if (tint.Value.w >= 1.f || !backdrop) // nothing shows through it, or the renderer can't copy the frame
        return add_plain(drawlist, min, max, tint, rounding);

    t_constants c = look(min, max, rounding);
    const ImVec2 framebuffer = to_framebuffer(ui::display_size);
    c.color_a = tint;
    c.params.y = to_pixels(radius);

    // it's blurred at a lower resolution, as low as the radius leaves nothing to see of: 2.5 to 5 of its pixels
    const int levels = backdrop_levels((int)framebuffer.x, (int)framebuffer.y);
    int level = ImMin(1, levels - 1);
    while (level + 1 < levels && 2.5f * (float)(2 << level) <= c.params.y)
        level++;
    const float size = (float)(1 << level);
    const float own = ImSqrt(ImMax(c.params.y * c.params.y - 2.2f * size * size, 0.f)); // going down to the level and back up blurs too, the rest is left to do
    c.params.z = (float)level;
    c.params.w = own / (size * 0.5f); // read from the level above
    add(drawlist, shaders::blur, c, min, max, false, backdrop, own + 3.f * size);
    commands.back().level = level;
}

void celosia::effects::background(ImDrawList* drawlist, ImVec2 min, ImVec2 max, ImColor base, ImColor one, ImColor two, float rounding) {
    const float strength = style::themes::active.effects.background;
    if (strength <= 0.f)
        return add_plain(drawlist, min, max, base, rounding);
    one.Value.w *= strength;
    two.Value.w *= strength;
    t_constants c = look(min, max, rounding);
    c.color_a = base;
    c.color_b = one;
    c.color_c = two;
    c.params.w = (float)fmod(time_at(slow_fps), 2.0 * 3.14159265358979 / 0.015); // when all of the blobs are back where they started, see background.hlsl
    add(drawlist, shaders::background, c, min, max, true);
}

void celosia::effects::noise(ImDrawList* drawlist, ImVec2 min, ImVec2 max, float strength, float rounding, float size, bool animated) {
    strength *= style::themes::active.effects.grain;
    if (strength <= 0.f)
        return;
    t_constants c = look(min, max, rounding);
    c.params.y = to_pixels(size);
    c.params.z = strength;
    c.params.w = animated ? (float)fmod(floor(time_at(24.f) * 24.0 + 0.5), 65536.0) : 0.f; // a new pattern 24 times a second, like film
    add_batched(drawlist, 2, shaders::noise, c, min, max, animated);
}

static const celosia::ui::t_kept kept(goes_on, last_time);
