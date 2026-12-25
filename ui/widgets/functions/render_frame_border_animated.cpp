#include "../../ui.h"

void celosia::widgets::render_frame_border_animated(t_id id, t_vec2 p_min, t_vec2 p_max, t_color fill_col, float rounding) // any component using this will be animated with no need for any further setup
{

    t_color animated_color = celosia::animations::set(celosia::animations::key("render_frame_border_animated", id), t_vec4(fill_col), celosia::style::themes::active.color_speed);

    const float border_size = celosia::style::frame::border_size;
    core::drawlist()->AddRect(p_min, p_max, animated_color, rounding, 0, border_size);
}