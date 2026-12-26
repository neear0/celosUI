#include "../ui.h"

// custom(): what every widget starts with, for the ones an app makes itself. the built-in ones do the same by hand

using celosia::widgets::t_custom;

static t_id turning = 0;                   // slide_turn: the item, and what it started from
static float turn_value = 0.f, turn_mouse = 0.f;

t_custom celosia::widgets::custom(const char* label, const t_custom_options& options) {
    const bool shows_only = options.shows_only;
    const t_id id = core::id(label);
    const t_vec2 label_size = options.label ? render::text::size(label, render::text::label_end(label)) : t_vec2();
    const t_vec2 padding = style::frame::size_padding;
    const auto pixels = [](float size) { return size < 0.f ? smaller(-rounded(-size * style::scale), -FLT_MIN) : rounded(size * style::scale); }; // 0 is another thing than close to it
    const t_vec2 size = core::item_size(t_vec2(pixels(options.size.x), pixels(options.size.y)), core::item_width(label_size.x), core::frame_height());
    const t_rect frame(core::cursor(), core::cursor() + size);
    const t_rect rect(frame.min, frame.max + t_vec2(label_size.x > 0.f ? style::general::inner_spacing.x + label_size.x : 0.f, 0.f));
    core::layout(rect, label_size.x > 0.f ? whole(larger((size.y - label_size.y) * 0.5f, 0.f)) : padding.y);

    t_custom out;
    out.id = id;
    out.label = label;
    out.rect = rect;
    out.frame = frame;
    out.min = options.about.min, out.max = options.about.max;
    out.step = options.about.step > 0.f ? options.about.step : (out.max - out.min) * 0.01f;
    out.visible = core::add(rect, shows_only ? 0 : id, options.flags);
    accessibility::item(options.role, label, options.about);
    if (!out.visible)
        return out;

    bool hovered = false, held = false;
    if (!shows_only)
        out.pressed = core::button(rect, id, &hovered, &held, options.flags);
    static_cast<t_item&>(out) = item(id, label, rect, frame, hovered, held);
    if (label_size.x > 0.f)
        render::text::draw(out.drawlist, t_vec2(frame.max.x + style::general::inner_spacing.x, frame.center().y - label_size.y * 0.5f), style::t_tone(style::tones::text), label, render::text::label_end(label));
    return out;
}

float t_custom::ease(const char* name, float goal, float speed) const { return animations::set(animations::key(name, id), goal, speed); }

t_color t_custom::ease(const char* name, const style::t_tone& goal) const { return animations::set(animations::key(name, id), goal.get(), style::themes::active.color_speed); }

t_vec2 t_custom::mouse() const {
    const t_vec2 size = frame.size(), at = input::mouse_pos() - frame.min;
    return t_vec2(size.x > 0.f ? saturate(at.x / size.x) : 0.f, size.y > 0.f ? saturate(at.y / size.y) : 0.f);
}

bool t_custom::slide(float* v, e_slide how) {
    assert(max > min && "say in options.about what it goes from and to");
    if (!visible)
        return false;
    float value = *v;
    core::step_value(id, &value, min, max, step, how != slide_right);
    if (double given; accessibility::given_number(id, &given))
        value = clamp((float)given, min, max);
    if (core::active() == id) {
        core::keeps_mouse();
        if (how == slide_turn) {
            if (core::activated(id) || turning != id)
                turning = id, turn_value = clamp(value, min, max), turn_mouse = input::mouse_pos().y;
            const float moved = turn_mouse - input::mouse_pos().y;
            if (moved != 0.f || *v == clamp(*v, min, max)) // a click alone leaves a value outside of the range as well
                value = clamp(turn_value + moved / (150.f * style::scale) * (max - min), min, max);
        }
        else
            value = lerp(min, max, how == slide_right ? mouse().x : 1.f - mouse().y);
    }
    if (value == *v)
        return false;
    *v = value;
    return true;
}

static const celosia::ui::t_kept kept(turning, turn_value, turn_mouse);
