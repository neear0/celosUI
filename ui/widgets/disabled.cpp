#include "../ui.h"

celosia::widgets::disabled::disabled(bool when) : before(core::disabled), opacity_before(style::opacity) {
    if (!when || core::disabled)
        return;
    core::disabled = true;
    style::opacity *= style::themes::active.disabled;
}

celosia::widgets::disabled::~disabled() {
    core::disabled = before;
    style::opacity = opacity_before;
}

celosia::widgets::t_item celosia::widgets::item(ImGuiID id, const char* label, const ImRect& rect, const ImRect& frame, bool hovered, bool held) {
    const float speed = style::themes::active.color_speed;
    t_item out;
    out.drawlist = core::drawlist();
    out.id = id;
    out.label = label;
    out.rect = rect;
    out.frame = frame;
    out.hovered = animations::set(animations::key("item_hovered", id), hovered ? 1.f : 0.f, speed);
    out.held = animations::set(animations::key("item_held", id), held ? 1.f : 0.f, speed);
    out.focused = core::focused(id);
    out.disabled = core::disabled;
    return out;
}
