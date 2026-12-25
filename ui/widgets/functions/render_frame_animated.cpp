#include "../../ui.h"

void celosia::widgets::render_frame_animated(t_id id, t_vec2 p_min, t_vec2 p_max, t_color fill_col, float rounding)
{

    t_color animated_color = celosia::animations::set(celosia::animations::key("render_frame_animated", id), t_vec4(fill_col), celosia::style::themes::active.color_speed);
    core::drawlist()->AddRectFilled(p_min, p_max, animated_color, rounding);
}