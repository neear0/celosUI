#include "../ui.h"

// tooltip() only notes what to show, draw_over() draws it once the whole frame is there, so it's on top

static struct {
    t_id key = 0;
    int frame = -1;       // the last one it was asked for in
    double since = 0.0;   // when the mouse came
    bool ready = false, dismissed = false;
    t_rect rect;
    std::string text;
} tip;
static double shown_last = -1.0; // when one was on screen, going from item to item the next comes at once

void celosia::widgets::tooltip(const char* text) {
    accessibility::help(text);
    const core::t_last& item = core::last;
    const bool keyboard = item.id != 0 && core::focused(item.id);
    if (!keyboard && !core::over_last())
        return;
    const t_id key = hash(text, item.id);
    if (tip.frame == core::frame() && tip.key != key) // one in it has its own
        return;
    const float delay = style::themes::active.tooltip.delay;
    if (tip.key != key || tip.frame < core::frame() - 1) {
        tip.key = key;
        tip.since = shown_last >= 0.0 && ui::time - shown_last < 0.1 ? ui::time - delay : ui::time;
        tip.dismissed = false;
    }
    tip.frame = core::frame();
    tip.dismissed |= input::mouse_down(input::left) || input::mouse_down(input::right); // it's being used, no need to explain it
    const double left = tip.since + delay - ui::time;
    tip.ready = left <= 0.0 && !tip.dismissed;
    if (tip.ready) {
        tip.rect = item.rect;
        tip.text = text;
    }
    else if (!tip.dismissed)
        ui::animate_in((float)left);
}

static void draw_tooltip() {
    using namespace celosia;
    if (tip.frame != core::frame() || !tip.ready)
        return;
    shown_last = ui::time;
    const style::t_look::t_tooltip& look = style::themes::active.tooltip;
    const t_vec2 padding = whole(style::frame::size_padding * 0.8f);
    const float width = smaller(look.width * style::scale, ui::display_size.x - padding.x * 4.f), gap = 6.f * style::scale;
    const t_vec2 text = core::font()->measure(tip.text.c_str(), nullptr, 0.f, width);
    const t_vec2 size = whole(text + padding * 2.f + t_vec2(0.99f, 0.99f));
    t_rect anchor = tip.rect;
    anchor.expand(t_vec2(0.f, gap));
    const core::t_surface* surface = popup::begin_floating(hash("##tooltip"), popup::place(anchor, size), size, padding, false);
    core::drawlist()->text(surface->pos + padding, look.text, tip.text.c_str(), nullptr, { .wrap_width = width });
    core::end_surface();
}

namespace celosia::widgets { void draw_toasts(); }

void celosia::widgets::draw_over() {
    draw_toasts();
    draw_tooltip();
}

static const celosia::ui::t_kept kept(tip, shown_last);
