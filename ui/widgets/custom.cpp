#include "../ui.h"

// custom(): what every widget starts with, for the ones an app makes itself. the built-in ones do the same by hand

using celosia::widgets::t_custom;

static ImGuiID turning = 0;                   // slide_turn: the item, and what it started from
static float turn_value = 0.f, turn_mouse = 0.f;

t_custom celosia::widgets::custom(const char* label, const t_custom_options& options) {
    const bool shows_only = options.shows_only;
    const ImGuiID id = core::id(label);
    const ImVec2 label_size = options.label ? render::text::size(label, render::text::label_end(label)) : ImVec2();
    const ImVec2 padding = style::frame::size_padding;
    const ImVec2 size = core::item_size(ImVec2(IM_ROUND(options.size.x * style::scale), IM_ROUND(options.size.y * style::scale)), core::item_width(label_size.x), core::frame_height());
    const ImRect frame(core::cursor(), core::cursor() + size);
    const ImRect rect(frame.Min, frame.Max + ImVec2(label_size.x > 0.f ? style::general::inner_spacing.x + label_size.x : 0.f, 0.f));
    core::layout(rect, label_size.x > 0.f ? IM_TRUNC(ImMax((size.y - label_size.y) * 0.5f, 0.f)) : padding.y);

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
        render::text::draw(out.drawlist, ImVec2(frame.Max.x + style::general::inner_spacing.x, frame.GetCenter().y - label_size.y * 0.5f), style::t_tone(style::tones::text), label, render::text::label_end(label));
    return out;
}

float t_custom::ease(const char* name, float goal, float speed) const { return animations::set(animations::key(name, id), goal, speed); }

ImColor t_custom::ease(const char* name, const style::t_tone& goal) const { return animations::set(animations::key(name, id), goal.get(), style::themes::active.color_speed); }

ImVec2 t_custom::mouse() const {
    const ImVec2 size = frame.GetSize(), at = input::mouse_pos() - frame.Min;
    return ImVec2(size.x > 0.f ? ImSaturate(at.x / size.x) : 0.f, size.y > 0.f ? ImSaturate(at.y / size.y) : 0.f);
}

bool t_custom::slide(float* v, e_slide how) {
    IM_ASSERT(max > min && "say in options.about what it goes from and to");
    if (!visible)
        return false;
    float value = *v;
    const float by = step * (input::key_down(keys::shift) ? 10.f : 1.f);
    const bool more = core::focus_key(id, how == slide_right ? keys::right : keys::up), less = core::focus_key(id, how == slide_right ? keys::left : keys::down);
    if (more != less) // a value outside of the range stays as it is until it's moved
        value = ImClamp(value + (more ? by : -by), min, max);
    if (double given; accessibility::given_number(id, &given))
        value = ImClamp((float)given, min, max);
    if (core::active() == id) {
        if (how == slide_turn) {
            if (core::activated(id) || turning != id)
                turning = id, turn_value = ImClamp(value, min, max), turn_mouse = input::mouse_pos().y;
            const float moved = turn_mouse - input::mouse_pos().y;
            if (moved != 0.f || *v == ImClamp(*v, min, max)) // a click alone leaves a value outside of the range as well
                value = ImClamp(turn_value + moved / (150.f * style::scale) * (max - min), min, max);
        }
        else
            value = ImLerp(min, max, how == slide_right ? mouse().x : 1.f - mouse().y);
    }
    if (value == *v)
        return false;
    *v = value;
    return true;
}

static const celosia::ui::t_kept kept(turning, turn_value, turn_mouse);
