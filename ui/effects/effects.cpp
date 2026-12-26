#include "../ui.h"

// the backend independent half of the effects: fills in the shader constants and puts each effect into the draw list as
// callback (switch to the effect's shader) -> geometry covering the effect -> callback (back to the one for everything else).
// the renderer half is platform::draw_effect() in win32/effects_d3d11.cpp and glfw/effects_vulkan.cpp

namespace celosia::effects::shaders { // from shaders/*.hlsl, see celosui_add_shader()
    extern const t_shader gradient, glow, blur, background, noise;
}

static std::vector<const celosia::effects::t_shader*>& registered() { // shaders register from static constructors, this is made with the first one
    static std::vector<const celosia::effects::t_shader*> list;
    return list;
}

celosia::effects::t_shader::t_shader(const char* name, const void* code, size_t size, int uses, t_fill (*make)(), const t_reload* reload, std::span<const t_parameter> parameters)
    : name(name), code(code), size(size), uses(uses), make(make), reload(reload), parameters(parameters), index((int)registered().size()) {
    registered().push_back(this);
}

const std::vector<const celosia::effects::t_shader*>& celosia::effects::all() { return registered(); }

const celosia::effects::t_shader* celosia::effects::find(std::string_view name) {
    for (const t_shader* shader : registered())
        if (name == shader->name)
            return shader;
    return nullptr;
}

static t_vec2 to_framebuffer(t_vec2 p) { // the shaders work in framebuffer pixels
    return t_vec2(p.x * celosia::ui::framebuffer_scale.x, p.y * celosia::ui::framebuffer_scale.y);
}

float celosia::effects::to_pixels(float size) {
    return size * celosia::ui::framebuffer_scale.x;
}

t_color celosia::effects::theme::accent() { return style::general::accent; }
t_color celosia::effects::theme::accent_end() { return style::themes::rgb_accent(style::general::accent); }
t_color celosia::effects::theme::background() { return style::themes::active.background; }
static std::optional<t_color> own_color;
struct t_own { // theme::own() while there's one of these
    t_own(const celosia::effects::t_shape& shape) { own_color = shape.color.get(); }
    ~t_own() { own_color.reset(); }
};
t_color celosia::effects::theme::own() { return own_color.value_or(accent()); }
t_color celosia::effects::theme::panel() { return style::themes::active.background_darker; }
t_color celosia::effects::theme::text() { return style::themes::active.text; }

static celosia::effects::t_constants look(t_vec2 min, t_vec2 max, float rounding) {
    celosia::effects::t_constants c = {};
    const t_vec2 a = to_framebuffer(min), b = to_framebuffer(max);
    c.rect = t_vec4(a.x, a.y, b.x, b.y);
    c.params.x = celosia::effects::to_pixels(rounding);
    return c;
}

static constexpr int max_levels = 5; // the frame and up to a sixteenth of it

int celosia::effects::backdrop_levels(int width, int height) {
    int levels = 1;
    while (levels < max_levels && (smaller(width, height) >> levels) > 0)
        levels++;
    return levels;
}

static bool goes_on = false;  // something in the frame moves with the time
static double last_time = 0.0; // ui::time of the frame before

static bool goes_by() { // also while the tools have the focus, they're about it
    using namespace celosia;
    return (input::focused() || core::costs::counting || effects::watch) && !accessibility::less_motion && effects::time_speed > 0.f;
}

// the time for something that moves as often a second as fps, or in every frame without one. the window can rest until it goes on
static double time_at(float fps, const celosia::effects::t_shader& shader) {
    using namespace celosia;
    const style::scoped who(core::costs::because, shader.name);
    const bool moves = goes_by();
    goes_on |= moves;
    if (fps <= 0.f) {
        if (moves)
            ui::animate();
        return effects::time;
    }
    const double step = floor(effects::time * fps + 0.01); // a wait can be over a bit early
    if (moves)
        ui::animate_in((float)(larger((step + 1.0) / fps - effects::time, 0.0) / effects::time_speed));
    return step / fps;
}

static std::vector<std::pair<t_drawlist*, int>> open; // the begin()s without an end() yet and their commands, -1 for one that couldn't

static float* add_command(const celosia::effects::t_shader& shader, int floats, float reach) { // returns where its constants go
    using namespace celosia::effects;
    const size_t first = constants.size();
    constants.resize(first + floats, 0.f);
    commands.push_back({ .shader = &shader, .first = (int)first, .floats = floats, .reach = reach });
    return &constants[first];
}

static void see(const t_drawlist* drawlist, const celosia::effects::t_shader& shader, const celosia::effects::t_fill* fill, t_vec2 min, t_vec2 max) { // for the tools, what there is of it
    using namespace celosia;
    t_rect rect(min, max);
    rect.clip(drawlist->clip());
    if (effects::watch && !rect.inverted() && !core::measuring())
        effects::watch(shader, fill, core::in_window(rect));
}

static void start(t_drawlist* drawlist) { // what's put into the draw list from here on is drawn by the last command
    drawlist->callback(celosia::platform::draw_effect, (void*)(intptr_t)(celosia::effects::commands.size() - 1));
}

static const celosia::effects::t_fill& as_drawn(const celosia::effects::t_fill& fill) { // the tools may have other values for it
    using namespace celosia::effects;
    const t_fill& now = up_to_date(fill);
    return instead && now ? instead(now) : now;
}

bool celosia::effects::t_fill::has_edge() const { return shader && as_drawn(*this).outside > 0.f; }

static const celosia::effects::t_fill& looked_at(t_drawlist* drawlist, t_vec2 min, t_vec2 max, const celosia::effects::t_fill& fill) {
    if (fill)
        see(drawlist, *fill.shader, &fill, min, max);
    return as_drawn(fill);
}

static void stop(t_drawlist* drawlist) {
    using celosia::effects::commands;
    drawlist->callback(reset_drawing, nullptr);
    for (size_t i = open.size(); i-- > 0;)
        if (open[i].first == drawlist && open[i].second >= 0) { // it was inside of a begin(), which goes on. as another command, the backdrop it needs is another one
            const celosia::effects::t_command again = commands[open[i].second];
            commands.push_back(again);
            start(drawlist);
            return;
        }
}

static void add(t_drawlist* drawlist, const celosia::effects::t_shader& shader, const celosia::effects::t_constants& c, t_vec2 min, t_vec2 max, bool moves = false, t_texture texture = nullptr, float reach = 0.f) { // one with its own main(). moves: params.w is a time
    see(drawlist, shader, nullptr, min, max);
    memcpy(add_command(shader, sizeof(c) / sizeof(float), reach), &c, sizeof(c));
    if (moves)
        celosia::effects::moving.push_back({ false, celosia::effects::commands.back().first + (int)(offsetof(celosia::effects::t_constants, params.w) / sizeof(float)) });
    start(drawlist);
    if (texture)
        drawlist->image(texture, min, max); // the renderer binds the texture of the draw, so the blur gets its backdrop
    else
        drawlist->fill_rect(min, max, white);
    stop(drawlist);
}

static bool inside(const t_drawlist* drawlist) { // of a begin()
    for (const auto& [list, command] : open)
        if (list == drawlist && command >= 0)
            return true;
    return false;
}

static void add_plain(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color color, float rounding) { // in place of an effect
    const bool in_shader = inside(drawlist); // it has a color of its own there, like the effect
    if (in_shader)
        drawlist->callback(reset_drawing, nullptr);
    drawlist->fill_rect(min, max, color, rounding);
    if (in_shader)
        stop(drawlist);
}

// one of batched.hlsli's, kind is which: 0 gradient, 1 glow, 2 noise. shader is it by itself
static void add_batched(t_drawlist* drawlist, int kind, const celosia::effects::t_shader& shader, const celosia::effects::t_constants& c, t_vec2 min, t_vec2 max, bool moves = false) {
    using namespace celosia::effects;
    if (shader.reloaded || batch.size() >= max_batched || inside(drawlist)) {
        add(drawlist, shader, c, min, max, moves);
        return;
    }
    see(drawlist, shader, nullptr, min, max);
    const t_vec2 uv(batched_uv + (float)batch.size(), (float)kind);
    if (moves)
        moving.push_back({ true, (int)((batch.size() * sizeof(t_batched) + offsetof(t_batched, params.w)) / sizeof(float)) });
    batch.push_back({ c.rect, c.color_a, c.color_b, c.params });
    batch_quads.push_back({ drawlist, drawlist->vertices.size() });
    drawlist->quad(min, max, uv, uv, white);
}

void celosia::effects::begin_again(t_drawlist* drawlist, const t_command& command, const float* from, t_vec2 by) {
    float* const out = add_command(*command.shader, command.floats, command.reach);
    memcpy(out, from, command.floats * sizeof(float));
    for (int i = 0; i < 4; i++) // the rect
        out[i] += i % 2 ? by.y : by.x;
    memcpy(commands.back().textures, command.textures, sizeof(command.textures));
    start(drawlist);
}

void celosia::effects::end_again(t_drawlist* drawlist) { stop(drawlist); }

int celosia::effects::batch_again(const t_drawlist* drawlist, int vertex, const t_batched& one, t_vec2 by) {
    if (batch.size() >= max_batched)
        return -1;
    batch.push_back(one);
    t_vec4& rect = batch.back().rect;
    rect = t_vec4(rect.x + by.x, rect.y + by.y, rect.z + by.x, rect.w + by.y);
    batch_quads.push_back({ drawlist, vertex });
    return (int)batch.size() - 1;
}

void celosia::effects::new_frame() {
    commands.clear();
    constants.clear();
    batch.clear();
    batch.reserve(max_batched);
    batch_quads.clear();
    core::changes::new_frame();
    moving.clear();
    open.clear();
#ifdef CELOSUI_SHADER_RELOAD
    reload_changed();
#endif
    if (goes_by())
        time += (goes_on ? ui::time - last_time : ui::delta_time) * time_speed; // while something moves the time goes on during a wait too
    last_time = ui::time;
    goes_on = false;
}

void celosia::effects::mirror(int constants_from, int batched_from, float about) {
    const float both = to_pixels(about);
    for (const t_command& command : commands)
        if (command.first >= constants_from) {
            constants_from = command.first + 1; // the same constants come again for what goes on after something inside of it, see stop()
            float* const rect = &constants[command.first]; // t_constants and t_inputs begin with it
            const float left = rect[0];
            rect[0] = both - rect[2];
            rect[2] = both - left;
        }
    for (size_t i = batched_from; i < batch.size(); i++) {
        t_vec4& rect = batch[i].rect;
        rect = t_vec4(both - rect.z, rect.y, both - rect.x, rect.w);
    }
}

static bool add_command(const celosia::effects::t_fill& fill, t_vec2 min, t_vec2 max, const celosia::effects::t_shape& shape, bool own_shape) { // false when it can't be drawn
    using namespace celosia;
    using namespace celosia::effects;
    if (!fill)
        return false;
    t_texture textures[max_textures] = {};
    int count = 0;
    if (fill.shader->uses & uses_backdrop)
        textures[count++] = platform::backdrop_texture();
    for (int i = 0; i < fill.images && count < max_textures; i++)
        textures[count++] = fill.image[i];
    for (int i = 0; i < count; i++)
        if (!textures[i])
            return false;

    t_inputs in = {};
    const t_vec2 a = to_framebuffer(min), b = to_framebuffer(max);
    in.rect = t_vec4(a.x, a.y, b.x, b.y);
    in.size = b - a;
    const bool moves = (fill.shader->uses & uses_time) != 0;
    if (moves) // only when it's used, a frame with nothing new isn't drawn
        in.time = (float)fmod(time_at(fill.fps, *fill.shader), 2.0 * 3.14159265358979 * 2000.0); // a float gets too coarse after a few hours. sin(time * speed) goes on where it was for a speed in steps of 0.0005
    if (fill.shader->uses & uses_mouse) {
        const t_vec2 mouse = input::mouse_pos();
        in.mouse = mouse.x == -FLT_MAX ? t_vec2(-10.f, -10.f) : (mouse - min) / larger(max - min, t_vec2(1.f, 1.f));
        if (core::mirrored() && mouse.x != -FLT_MAX) // a shader isn't, it begins at the left like a picture
            in.mouse.x = 1.f - in.mouse.x;
    }
    in.rounding = to_pixels(shape.rounding);
    in.hovered = shape.hovered;
    in.held = shape.held;
    in.scale = to_pixels(style::scale);
    in.own_shape = own_shape ? 1.f : 0.f;
    in.alpha = shape.alpha * style::opacity;
    in.right_to_left = core::mirrored() ? 1.f : 0.f;

    float* out = add_command(*fill.shader, fill.floats, fill.reach < FLT_MAX ? to_pixels(fill.reach * style::scale) : FLT_MAX);
    memcpy(commands.back().textures, textures, sizeof(textures));
    memcpy(out, &in, sizeof(in));
    fill.write(fill, out);
    if (moves)
        moving.push_back({ false, commands.back().first + (int)(offsetof(t_inputs, time) / sizeof(float)) });
    return true;
}

bool celosia::effects::draw(t_drawlist* drawlist, t_vec2 min, t_vec2 max, const t_fill& given, const t_shape& shape) {
    const t_own own(shape);
    const t_fill& fill = looked_at(drawlist, min, max, given);
    if (!add_command(fill, min, max, shape, false))
        return false;
    const float outside = larger(fill.outside * style::scale, 0.f);
    if (outside > 0.f) { // it may go past the panel it's in, but not where the panel cuts off the shape itself
        t_vec2 clip_min = drawlist->clip().min, clip_max = drawlist->clip().max;
        if (min.x >= clip_min.x) clip_min.x -= outside;
        if (min.y >= clip_min.y) clip_min.y -= outside;
        if (max.x <= clip_max.x) clip_max.x += outside;
        if (max.y <= clip_max.y) clip_max.y += outside;
        drawlist->push_clip(clip_min, clip_max);
    }
    const t_vec2 pixel = ui::framebuffer_scale, from = (min - t_vec2(outside, outside)) * pixel, to = (max + t_vec2(outside, outside)) * pixel; // all of the ones that are partly in it, for a smooth edge
    start(drawlist);
    drawlist->fill_rect(t_vec2(floorf(from.x), floorf(from.y)) / pixel, t_vec2(ceilf(to.x), ceilf(to.y)) / pixel, white);
    stop(drawlist);
    if (outside > 0.f)
        drawlist->pop_clip();
    return true;
}

bool celosia::effects::begin(t_drawlist* drawlist, t_vec2 min, t_vec2 max, const t_fill& fill, const t_shape& shape) {
    const t_own own(shape);
    const bool can = add_command(looked_at(drawlist, min, max, fill), min, max, shape, true);
    open.push_back({ drawlist, can ? (int)commands.size() - 1 : -1 });
    if (can)
        start(drawlist);
    return can;
}

void celosia::effects::end(t_drawlist* drawlist) {
    if (open.empty())
        return;
    const bool could = open.back().second >= 0;
    open.pop_back();
    if (could)
        stop(drawlist);
}

void celosia::effects::draw(t_drawlist* drawlist, const t_shader& shader, t_vec2 min, t_vec2 max, t_constants c) {
    c.rect = look(min, max, 0.f).rect;
    c.params.x = to_pixels(c.params.x);
    const bool backdrop = (shader.uses & uses_backdrop) != 0;
    const t_texture texture = backdrop ? platform::backdrop_texture() : nullptr;
    if (backdrop && !texture) // the renderer can't copy the frame
        return;
    add(drawlist, shader, c, min, max, false, texture, FLT_MAX); // it may read anywhere
}

void celosia::effects::gradient(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color a, t_color b, float rounding, float angle, float speed) {
    const float strength = style::themes::active.effects.gradient;
    if (strength <= 0.f)
        return add_plain(drawlist, min, max, a, rounding);
    if (strength < 1.f)
        b = lerp(a.value, b.value, strength);
    t_constants c = look(min, max, rounding);
    c.color_a = a;
    c.color_b = b;
    c.params.y = core::mirrored() ? pi - angle : angle;
    c.params.z = speed;
    c.params.w = speed != 0.f ? (float)fmod(time_at(slow_fps, shaders::gradient), 2.0 / fabs(speed)) : 0.f; // starts over after a round, a float would get too coarse after a few days
    add_batched(drawlist, 0, shaders::gradient, c, min, max, speed != 0.f);
}

void celosia::effects::glow(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color color, float rounding, float radius) {
    color.value.w *= style::themes::active.effects.glow;
    if (color.value.w <= 0.f)
        return;
    t_constants c = look(min, max, rounding);
    c.color_a = color;
    c.params.y = to_pixels(radius);

    const t_vec2 reach(radius, radius);
    drawlist->push_clip(drawlist->clip().min - reach, drawlist->clip().max + reach); // the glow may spill a little past the clip rect
    add_batched(drawlist, 1, shaders::glow, c, min - reach, max + reach);
    drawlist->pop_clip();
}

void celosia::effects::blur(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color tint, float rounding, float radius) {
    const t_texture backdrop = platform::backdrop_texture();
    tint.value.w = style::window::glass_alpha(tint.value.w);
    if (tint.value.w >= 1.f || !backdrop) // nothing shows through it, or the renderer can't copy the frame
        return add_plain(drawlist, min, max, tint, rounding);

    t_constants c = look(min, max, rounding);
    const t_vec2 framebuffer = to_framebuffer(ui::display_size);
    c.color_a = tint;
    c.params.y = to_pixels(radius);

    // it's blurred at a lower resolution, as low as the radius leaves nothing to see of: 2.5 to 5 of its pixels
    const int levels = backdrop_levels((int)framebuffer.x, (int)framebuffer.y);
    int level = smaller(1, levels - 1);
    while (level + 1 < levels && 2.5f * (float)(2 << level) <= c.params.y)
        level++;
    const float size = (float)(1 << level);
    const float own = sqrtf(larger(c.params.y * c.params.y - 2.2f * size * size, 0.f)); // going down to the level and back up blurs too, the rest is left to do
    c.params.z = (float)level;
    c.params.w = own / (size * 0.5f); // read from the level above
    add(drawlist, shaders::blur, c, min, max, false, backdrop, own + 3.f * size);
    commands.back().level = level;
}

void celosia::effects::background(t_drawlist* drawlist, t_vec2 min, t_vec2 max, t_color base, t_color one, t_color two, float rounding) {
    const float strength = style::themes::active.effects.background;
    if (strength <= 0.f)
        return add_plain(drawlist, min, max, base, rounding);
    one.value.w *= strength;
    two.value.w *= strength;
    t_constants c = look(min, max, rounding);
    c.color_a = base;
    c.color_b = one;
    c.color_c = two;
    c.params.w = (float)fmod(time_at(slow_fps, shaders::background), 2.0 * 3.14159265358979 / 0.015); // when all of the blobs are back where they started, see background.hlsl
    add(drawlist, shaders::background, c, min, max, true);
}

void celosia::effects::noise(t_drawlist* drawlist, t_vec2 min, t_vec2 max, float strength, float rounding, float size, bool animated) {
    strength *= style::themes::active.effects.grain;
    if (strength <= 0.f)
        return;
    t_constants c = look(min, max, rounding);
    c.params.y = to_pixels(size);
    c.params.z = strength;
    c.params.w = animated ? (float)fmod(floor(time_at(24.f, shaders::noise) * 24.0 + 0.5), 65536.0) : 0.f; // a new pattern 24 times a second, like film
    add_batched(drawlist, 2, shaders::noise, c, min, max, animated);
}

static const celosia::ui::t_kept kept(goes_on, last_time, celosia::effects::watch, celosia::effects::time_speed);
static const celosia::ui::t_kept shared(celosia::ui::of_app, celosia::effects::instead);
