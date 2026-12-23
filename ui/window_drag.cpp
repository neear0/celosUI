#include "ui.h"

static bool dragging = false;
static ImVec2 grabbed; // where in the window

void celosia::window::drag() { // ui::build() calls it once the window is drawn
    if (dragging) {
        dragging = input::mouse_down(input::left);
        if (dragging) { // once released the window stays where it is, even if the cursor moved since the last frame
            static ImVec2 last;
            const ImVec2 pos = platform::cursor_pos() - grabbed; // on the screen, the window moves under the mouse
            if (pos.x != last.x || pos.y != last.y)
                platform::move(pos);
            last = pos;
        }
        return;
    }

    // the window's own click, so one on another window over this one doesn't move it. not one that landed on an item
    const ImVec2 mouse = input::mouse_pos();
    if (input::mouse_clicked(input::left) && core::active() == 0 && ImRect(0.f, 0.f, ui::size.x, style::titlebar::height).Contains(mouse)) {
        dragging = true;
        grabbed = mouse;
    }
}
