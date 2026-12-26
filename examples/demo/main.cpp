#include "demo.h"

int main() {
    demo::looks();
    demo::images(); // they're made while the window is
    celosia::platform::resizable = true;
    celosia::platform::min_size = celosia::t_vec2(900.f, 600.f);
    return celosia::ui::run("Celosia UI", demo::window);
}
