#include "ui.h"

static void build_one(void (*window)()) {
    using namespace celosia;
    ui::begin();

    render::tab_content.drawlist = nullptr;
    render::tab_content.children.resize(0);

    if (ui::active) {
        render::groupbox::area(t_rect(t_vec2(0.f, 0.f), ui::size));
        window();
    }
    if (!core::trial) {
        window::drag();
        animations::functions::tab_switch();
    }
    core::end_frame();
}

namespace celosia::core { void begin_trial(); void end_trial(); }

void celosia::core::try_out(void (*window)(), const std::function<void()>& look) {
    const style::scoped not_counted(costs::counting, false);
    const style::scoped at_once(accessibility::reduced_motion, accessibility::on);
    const style::scoped stands_still(animations::delta_time, 0.f), stood_still(ui::delta_time, 0.f);
    const style::scoped no_mouse(input::pointing, input::t_pointing{ .on = true, .pos = t_vec2(-FLT_MAX, -FLT_MAX) });
    const t_vec2 size = ui::size;
    begin_trial();
    build_one(window);
    if (look)
        look();
    end_trial();
    ui::size = size;
}

void celosia::ui::build(void (*window)()) {
    if (core::trials)
        core::trials(window);
    build_one(window);
}

void celosia::ui::render(void (*window)()) {
    build(window);
    show();
}
