#include "../ui.h"

// far from zero, like at the end of a long list, a step can be less than what a float can tell apart. it has to arrive anyway,
// a window with something that never does would never rest
static float step_by(float current_value, float by, float goal_value) {
    const float next = current_value + by;
    return next == current_value && by != 0.f ? nextafterf(current_value, goal_value) : next;
}

float celosia::animations::functions::calc_linear(float current_value, const float goal_value, float speed) {
    speed += animations::base_speed;

    if (speed < 0)
        speed = 0;

    if (current_value == goal_value || accessibility::less_motion) return goal_value;
    ui::animate();

    if (current_value > goal_value) {
        current_value = step_by(current_value, -speed * delta_time, goal_value);
        if (current_value <= goal_value)
            return goal_value;
    }
    else if (current_value < goal_value)
    {
        current_value = step_by(current_value, speed * delta_time, goal_value);
        if (current_value >= goal_value)
            return goal_value;
    }

    return current_value;
}

float celosia::animations::functions::calc_smooth(float current_value, const float goal_value, float speed) {
    speed += base_speed;

    if (speed < 0)
        speed = 0;

    // close enough to stop: a thousandth is below a pixel and below a step of an 8 bit color.
    // snapping from further away shows as a jump at the end
    if (fabsf(goal_value - current_value) < 0.001f || accessibility::less_motion)
        return goal_value;
    ui::animate();

    // the same share of the way each second, whatever the frame rate
    return step_by(current_value, (goal_value - current_value) * (1.f - expf(-speed * delta_time)), goal_value);
}

static double last_forget = 0.0;

void celosia::animations::new_frame() {
    // the frame time measured on the cpu jitters a few ms around the display's refresh interval (13 to 21 ms at 60 Hz),
    // while the frames are shown evenly. stepping by it moves animations unevenly from frame to frame, an average steps evenly.
    // a frame that is much longer or shorter (a hitch, or the frame rate changing) is taken as it is so animations don't lag behind
    const float dt = ui::delta_time;
    if (delta_time <= 0.f || dt > delta_time * 1.5f || dt < delta_time / 1.5f)
        delta_time = dt;
    else
        delta_time += (dt - delta_time) * 0.1f;

    // once a second, drop what hasn't been animated for a while, e.g. the items of a tab that isn't open
    const double now = ui::time;
    if (now - last_forget >= 1.0) {
        last_forget = now;
        std::erase_if(values, [now](const auto& entry) { return now - entry.second.last_used > forget_after; });
    }
}

t_id celosia::animations::key(std::string_view name, t_id seed) {
    return hash_bytes(name.data(), name.size(), seed);
}

float celosia::animations::get(t_id id) {
    auto it = values.find(id);
    return it != values.end() ? it->second.value.x : 0.f;
}

void celosia::animations::snap(t_id id, float value) {
    values[id] = { t_vec4(value, 0.f, 0.f, 0.f), ui::time };
}

static t_vec4& use(t_id id, const t_vec4& goal) { // id's value, marked as used this frame. a new one starts at goal, so items don't fade in when they appear
    auto [it, created] = celosia::animations::values.try_emplace(id);
    if (created)
        it->second.value = goal;
    it->second.last_used = celosia::ui::time;
    return it->second.value;
}

static float step(float current_value, const float goal_value, float speed, celosia::animations::e_method method) {
    if (method == celosia::animations::e_method::linear)
        return celosia::animations::functions::calc_linear(current_value, goal_value, speed);
    return celosia::animations::functions::calc_smooth(current_value, goal_value, speed);
}

float celosia::animations::set(t_id id, const float goal_value, float speed, e_method method) {
    t_vec4& v = use(id, t_vec4(goal_value, 0.f, 0.f, 0.f));
    v.x = step(v.x, goal_value, speed, method);
    return v.x;
}

t_vec2 celosia::animations::set(t_id id, const t_vec2 goal_value, float speed, e_method method) {
    t_vec4& v = use(id, t_vec4(goal_value.x, goal_value.y, 0.f, 0.f));
    v.x = step(v.x, goal_value.x, speed, method);
    v.y = step(v.y, goal_value.y, speed, method);
    return t_vec2(v.x, v.y);
}

t_vec4 celosia::animations::set(t_id id, const t_vec4 goal_value, float speed, e_method method) {
    t_vec4& v = use(id, goal_value);
    v.x = step(v.x, goal_value.x, speed, method);
    v.y = step(v.y, goal_value.y, speed, method);
    v.z = step(v.z, goal_value.z, speed, method);
    v.w = step(v.w, goal_value.w, speed, method);
    return v;
}

static const celosia::ui::t_kept kept(last_forget);
