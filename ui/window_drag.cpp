#include "ui.h"

// the window moves by its titlebar and resizes by its edges, both followed here instead of by the system: windows' own
// loop for it stops the app while the mouse is held

static bool dragging = false;
static ImVec2 grabbed;     // where in the window, moving it

enum e_edge { edge_left = 1, edge_right = 2, edge_top = 4, edge_bottom = 8 };
static int over = 0;       // the edges under the mouse
static int resizing = 0;   // the ones being pulled
static ImRect start;       // the window when that began, and the mouse on the screen
static ImVec2 start_mouse;

static bool same(ImVec2 a, ImVec2 b) { return a.x == b.x && a.y == b.y; }

bool celosia::window::over_edge(bool enabled) {
    over = 0;
    if (resizing)
        return true;
    if (!enabled || dragging || !platform::resizable || platform::window_state() != platform::window_normal || input::mouse_down(input::left) && !input::mouse_clicked(input::left))
        return false;
    const ImVec2 mouse = input::mouse_pos();
    const float edge = style::window::resize_edge * style::scale;
    const ImRect window(ImVec2(0.f, 0.f), ui::size);
    if (!window.Contains(mouse) || ImRect(window.Min + ImVec2(edge, edge), window.Max - ImVec2(edge, edge)).Contains(mouse))
        return false;
    const float corner = edge * 3.f; // easier to hit than the edge is thick
    over = (mouse.x < corner ? edge_left : mouse.x >= window.Max.x - corner ? edge_right : 0) | (mouse.y < corner ? edge_top : mouse.y >= window.Max.y - corner ? edge_bottom : 0);
    if ((over & (edge_left | edge_right)) && (over & (edge_top | edge_bottom))) // a corner
        return true;
    over = mouse.x < edge ? edge_left : mouse.x >= window.Max.x - edge ? edge_right : mouse.y < edge ? edge_top : edge_bottom;
    return true;
}

static void resize() {
    using namespace celosia;
    const ImVec2 moved = platform::cursor_pos() - start_mouse;
    const ImVec2 smallest(ImMin(IM_ROUND(platform::min_size.x * style::scale), start.GetWidth()), ImMin(IM_ROUND(platform::min_size.y * style::scale), start.GetHeight()));
    ImRect rect = start;
    if (resizing & edge_left) rect.Min.x = ImMin(start.Min.x + moved.x, start.Max.x - smallest.x);
    if (resizing & edge_right) rect.Max.x = ImMax(start.Max.x + moved.x, start.Min.x + smallest.x);
    if (resizing & edge_top) rect.Min.y = ImMin(start.Min.y + moved.y, start.Max.y - smallest.y);
    if (resizing & edge_bottom) rect.Max.y = ImMax(start.Max.y + moved.y, start.Min.y + smallest.y);
    static ImRect last;
    if (!same(rect.Min, last.Min) || !same(rect.Max, last.Max))
        platform::set_window_rect(rect);
    last = rect;
}

static void move() {
    using namespace celosia;
    static float scale = 1.f; // of the monitor it's on, the place it's held by grows along
    static ImVec2 last;
    static bool pulled = false; // off a maximized window
    const ImVec2 mouse = platform::cursor_pos();
    if (input::mouse_clicked(input::left)) {
        scale = style::scale;
        last = platform::window_rect().Min; // the mouse may have gone on since it clicked
        pulled = false;
        return;
    }
    if (platform::window_state() == platform::window_maximized) { // it comes back to its own size once it's pulled away, under the mouse
        ui::animate(); // the system may take a while
        if (pulled || ImLengthSqr(mouse - grabbed - last) < 25.f * style::scale * style::scale)
            return;
        pulled = true;
        grabbed.x /= ui::size.x; // as far along the titlebar as it was
        platform::restore();
        return;
    }
    if (pulled) {
        pulled = false;
        grabbed.x = IM_ROUND(grabbed.x * platform::window_rect().GetWidth());
        last = ImVec2(-FLT_MAX, -FLT_MAX);
    }
    if (scale != style::scale) {
        grabbed *= style::scale / scale;
        scale = style::scale;
    }
    const ImVec2 pos = mouse - grabbed; // on the screen, the window moves under the mouse
    if (!same(pos, last))
        platform::move(pos);
    last = pos;
}

void celosia::window::drag() { // once the window is drawn
    const bool clicked = input::mouse_clicked(input::left) && core::active() == 0; // the window's own click, so one on another window over this one doesn't move it. not one that landed on an item
    if (!input::mouse_down(input::left)) // the window stays where it is then, even if the cursor moved since the last frame
        dragging = resizing = 0;
    else if (clicked && over) {
        resizing = over;
        start = platform::window_rect();
        start_mouse = start.Min + input::mouse_pos(); // where it clicked, it may be further by now
    }
    else if (clicked && platform::window_state() != platform::window_fullscreen && ImRect(0.f, 0.f, ui::size.x, style::titlebar::height).Contains(input::mouse_pos())) {
        if (platform::resizable && input::mouse_clicks(input::left) == 2)
            platform::window_state() == platform::window_maximized ? platform::restore() : platform::maximize();
        else {
            dragging = true;
            grabbed = input::mouse_pos();
        }
    }

    if (dragging)
        move();
    if (resizing)
        resize();
    if (const int edges = resizing ? resizing : over) {
        const bool x = edges & (edge_left | edge_right), y = edges & (edge_top | edge_bottom);
        ui::cursor = !y ? ui::cursor_resize_x : !x ? ui::cursor_resize_y : (edges & edge_left ? 1 : 0) == (edges & edge_top ? 1 : 0) ? ui::cursor_resize_down : ui::cursor_resize_up;
    }
}
