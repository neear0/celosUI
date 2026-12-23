#include "ui.h"

void celosia::ui::build(void (*window)()) {
    begin();

    render::tab_content.drawlist = nullptr;
    render::tab_content.children.resize(0);

    if (ui::active) {
        render::groupbox::area(ImRect(ImVec2(0.f, 0.f), ui::size));
        window();
        window::drag();
    }

    animations::functions::tab_switch();
    core::end_frame();
}

void celosia::ui::render(void (*window)()) {
    build(window);
    platform::present();
}
