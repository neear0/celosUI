#include "demo.h"

int main() {
    demo::images(); // they're decoded while the window is made
    celosia::platform::resizable = true;
    celosia::platform::min_size = celosia::t_vec2(600.f, 420.f);
    return celosia::ui::run("Celosia UI", demo::window);
}
