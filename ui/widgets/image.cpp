#include "../ui.h"

void celosia::widgets::image(const char* name, t_vec2 size, float rounding) {
    const celosia::resources::images::t_image image = celosia::resources::images::get(name); // a copy, it's a pointer and a size
    if (!image.texture)
        return;
    if (size.x <= 0.f || size.y <= 0.f)
        size = image.size;

    const t_rect bb(core::cursor(), core::cursor() + size);
    core::layout(bb);
    const bool visible = core::add(bb, 0);
    accessibility::item(accessibility::e_role::image, name);
    if (!visible)
        return;
    core::drawlist()->AddImageRounded(image.texture, bb.Min, bb.Max, t_vec2(0, 0), t_vec2(1, 1), white, rounding);
}
