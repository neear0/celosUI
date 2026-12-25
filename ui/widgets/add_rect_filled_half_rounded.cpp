#include "../ui.h"

void celosia::widgets::add_rect_filled_half_rounded(t_drawlist* drawlist, const t_vec2& min, const t_vec2& max, const t_color& clr, float rounding) {
	drawlist->AddRectFilled(min, max, clr, rounding);
	drawlist->AddRectFilled(t_vec2(min.x, min.y + (max.y - min.y) / 2), max, clr, 0);
}
