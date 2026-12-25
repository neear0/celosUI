#include "ui.h"

// the window moves by its titlebar and resizes by its edges. where the system can do that well it takes over once the mouse moves
// (platform::drag()), otherwise both are followed here: windows' own loop for it stops the app while the mouse is held

using celosia::platform::edge_left, celosia::platform::edge_right, celosia::platform::edge_top, celosia::platform::edge_bottom;

static bool dragging = false;
static t_vec2 grabbed;     // where in the window, moving it
static t_vec2 start_mouse; // where on the screen it began
static bool asked = false; // the system, to take it from there
static bool ours = false;  // it left it to us

static int over = 0;       // the edges under the mouse
static int resizing = 0;   // the ones being pulled
static t_rect start;       // the window when that began
static t_rect resized_to;  // what the window was last told

static bool moved = false;  // since it was grabbed
static t_vec2 own_size;     // what a snapped window goes back to when it's pulled away, at scale 1. 0 when it isn't

static bool same(t_vec2 a, t_vec2 b) { return a.x == b.x && a.y == b.y; }

bool celosia::window::over_edge(bool enabled) {
    over = 0;
    if (resizing)
        return true;
    if (!enabled || dragging || !platform::resizable || platform::window_state() != platform::window_normal || input::mouse_down(input::left) && !input::mouse_clicked(input::left))
        return false;
    const t_vec2 mouse = input::mouse_in_window();
    const float edge = style::window::resize_edge * style::scale;
    const t_rect window(t_vec2(0.f, 0.f), ui::size);
    if (!window.contains(mouse) || t_rect(window.min + t_vec2(edge, edge), window.max - t_vec2(edge, edge)).contains(mouse))
        return false;
    const float corner = edge * 3.f; // easier to hit than the edge is thick
    over = (mouse.x < corner ? edge_left : mouse.x >= window.max.x - corner ? edge_right : 0) | (mouse.y < corner ? edge_top : mouse.y >= window.max.y - corner ? edge_bottom : 0);
    if ((over & (edge_left | edge_right)) && (over & (edge_top | edge_bottom))) // a corner
        return true;
    over = mouse.x < edge ? edge_left : mouse.x >= window.max.x - edge ? edge_right : mouse.y < edge ? edge_top : edge_bottom;
    return true;
}

static void resize(t_vec2 mouse) {
    using namespace celosia;
    const t_vec2 moved = mouse - start_mouse;
    const t_vec2 smallest(smaller(rounded(platform::min_size.x * style::scale), start.width()), smaller(rounded(platform::min_size.y * style::scale), start.height()));
    t_rect rect = start;
    if (resizing & edge_left) rect.min.x = smaller(start.min.x + moved.x, start.max.x - smallest.x);
    if (resizing & edge_right) rect.max.x = larger(start.max.x + moved.x, start.min.x + smallest.x);
    if (resizing & edge_top) rect.min.y = smaller(start.min.y + moved.y, start.max.y - smallest.y);
    if (resizing & edge_bottom) rect.max.y = larger(start.max.y + moved.y, start.min.y + smallest.y);
    own_size = t_vec2(0.f, 0.f);
    if (!same(rect.min, resized_to.min) || !same(rect.max, resized_to.max))
        platform::set_window_rect(rect);
    resized_to = rect;
}

static t_vec2 size_before_snap() {
    using namespace celosia;
    const t_vec2 size = platform::size_before_snap();
    return size.x > 0.f ? size : t_vec2(rounded(own_size.x * style::scale), rounded(own_size.y * style::scale));
}

static celosia::platform::t_screen screen; // the one the mouse was on last
static t_rect place;            // where the window goes when it's let go now
static bool at_place = false;   // it does, the mouse is at the edge of the screen
static bool maximizes = false;  // place is all of the screen
static float preview_shown = 0.f;

// a half of the screen at its left or right edge, a quarter in a corner and all of it at the top. the system only does this
// for a window that it's moving itself
static bool find_place(t_vec2 mouse) {
    using namespace celosia;
    if (!platform::resizable || !platform::snapping || platform::window_state() != platform::window_normal)
        return false;
    if (!screen.all.contains(mouse))
        screen = platform::screen_at(mouse);
    const bool left = mouse.x <= screen.all.min.x, right = mouse.x >= screen.all.max.x - 1.f, top = mouse.y <= screen.all.min.y;
    if (!screen.snaps || screen.all.width() <= 0.f || !left && !right && !top)
        return false;
    place = screen.work;
    maximizes = !left && !right;
    if (maximizes)
        return true;
    const float corner = screen.all.height() * 0.1f;
    const t_vec2 center(whole(place.center().x), whole(place.center().y));
    (left ? place.max.x : place.min.x) = center.x;
    if (mouse.y < screen.all.min.y + corner)
        place.max.y = center.y;
    else if (mouse.y >= screen.all.max.y - corner)
        place.min.y = center.y;
    return true;
}

static void snap() { // it was let go
    using namespace celosia;
    if (!find_place(platform::cursor_pos()) && !at_place) // the mouse may have slipped off the edge since the preview showed
        return;
    if (maximizes)
        platform::maximize();
    else {
        own_size = platform::window_rect().size() / style::scale;
        platform::set_window_rect(place);
    }
    preview_shown = 0.f; // the window takes its place
    platform::show_preview({});
}

static float moved_scale = 1.f; // of the monitor it's on, the place it's held by grows along
static t_vec2 moved_to;
static bool pulled = false;     // off a maximized window

static void preview() {
    using namespace celosia;
    if (!at_place && preview_shown == 0.f)
        return;
    const style::t_look::t_snap& look = style::themes::active.snap;
    preview_shown = animations::functions::calc_smooth(preview_shown, at_place ? 1.f : 0.f, look.speed);
    const float gap = rounded(look.gap * style::scale);
    platform::t_preview preview;
    preview.rect = t_rect(place.min + t_vec2(gap, gap), place.max - t_vec2(gap, gap));
    preview.fill = look.fill;
    preview.border = look.border;
    preview.border_size = rounded(look.border_size * style::scale);
    preview.rounding = look.rounding * style::scale;
    preview.opacity = preview.fill >> 24 || preview.border >> 24 ? preview_shown : 0.f;
    platform::show_preview(preview);
}

// the corners' pixels by how far they are from the curve, inside is below 0
std::vector<uint32_t> celosia::platform::preview_corners(const t_preview& preview, int* corner) {
    const t_vec2 half = preview.rect.size() * 0.5f;
    const float rounding = clamp(preview.rounding, 0.f, smaller(half.x, half.y));
    *corner = larger(0, (int)smaller(ceilf(larger(rounding, preview.border_size)), smaller(half.x, half.y) - 0.5f));
    const int size = *corner * 2 + 1;
    const t_vec4 fill = t_color(preview.fill), border = t_color(preview.border);
    std::vector<uint32_t> pixels((size_t)size * size);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            const t_vec2 to_curve(rounding - smaller(x, size - 1 - x) - 0.5f, rounding - smaller(y, size - 1 - y) - 0.5f);
            const float outside = sqrtf(length_squared(t_vec2(larger(to_curve.x, 0.f), larger(to_curve.y, 0.f)))) + smaller(larger(to_curve.x, to_curve.y), 0.f) - rounding;
            const float all = saturate(0.5f - outside), inner = saturate(0.5f - outside - preview.border_size);
            const float with_border = border.w * (all - inner), with_fill = fill.w * inner;
            const auto channel = [&](float of_border, float of_fill) { return (uint32_t)((of_border * with_border + of_fill * with_fill) * 255.f + 0.5f); };
            pixels[(size_t)y * size + x] = channel(1.f, 1.f) << 24 | channel(border.x, fill.x) << 16 | channel(border.y, fill.y) << 8 | channel(border.z, fill.z);
        }
    return pixels;
}

static void move(t_vec2 mouse) {
    using namespace celosia;
    if (platform::window_state() == platform::window_maximized) { // it comes back to its own size once it's pulled away, under the mouse
        const style::scoped who(core::costs::because, "moving the window");
        ui::animate(); // the system may take a while
        if (pulled || length_squared(mouse - grabbed - moved_to) < 25.f * style::scale * style::scale)
            return;
        pulled = true;
        grabbed.x /= ui::size.x; // as far along the titlebar as it was
        platform::restore();
        return;
    }
    if (pulled) {
        pulled = false;
        grabbed.x = rounded(grabbed.x * platform::window_rect().width());
        moved_to = t_vec2(-FLT_MAX, -FLT_MAX);
    }
    if (const t_vec2 size = size_before_snap(); size.x > 0.f) { // the same for one that's snapped
        if (length_squared(mouse - grabbed - moved_to) < 25.f * style::scale * style::scale)
            return;
        grabbed.x = rounded(grabbed.x / ui::size.x * size.x);
        own_size = t_vec2(0.f, 0.f);
        moved = true;
        moved_to = mouse - grabbed;
        platform::set_window_rect(t_rect(moved_to, moved_to + size));
        return;
    }
    if (moved_scale != style::scale) {
        grabbed *= style::scale / moved_scale;
        moved_scale = style::scale;
    }
    const t_vec2 pos = mouse - grabbed; // on the screen, the window moves under the mouse
    if (!same(pos, moved_to)) {
        platform::move(pos);
        moved = true;
    }
    moved_to = pos;
}

void celosia::window::follow_mouse() { // before the frame is laid out, so on windows the window never has another size than the frame it's shown with
    if (!dragging && !resizing)
        return;
    if (!input::mouse_down(input::left) || !ui::active) { // the window stays where it is then, even if the cursor moved since the last frame
        if (dragging && ours && moved && ui::active)
            snap();
        dragging = moved = at_place = false;
        resizing = 0;
        return;
    }
    const t_vec2 mouse = platform::cursor_pos();
    t_vec2 from = start_mouse;
    if (!asked && !same(mouse, from)) {
        asked = true;
        if (length_squared(mouse - from) > 32.f * 32.f) { // in a single frame. gnome doesn't take it then, and kde puts the mouse back
            from = mouse;
            if (platform::window_state() == platform::window_normal)
                dragging ? move(mouse) : resize(mouse);
        }
    }
    if (asked && !ours)
        ours = !platform::drag(resizing, from);
    if (ours) {
        dragging ? move(mouse) : resize(mouse);
        at_place = dragging && moved && find_place(mouse);
    }
}

void celosia::window::drag() { // once it's drawn
    if (!ui::active)
        over = 0;
    else if (input::mouse_clicked(input::left) && core::active() == 0) { // the window's own click, so one on another window over this one doesn't move it. not one that landed on an item
        if (over) {
            resizing = over;
            start = resized_to = platform::window_rect();
        }
        else if (platform::window_state() != platform::window_fullscreen && t_rect(0.f, 0.f, ui::size.x, style::titlebar::height).contains(input::mouse_in_window())) {
            if (platform::resizable && input::mouse_clicks(input::left) == 2)
                platform::window_state() == platform::window_maximized ? platform::restore() : platform::maximize();
            else {
                dragging = true;
                grabbed = input::mouse_in_window();
                moved_scale = style::scale;
                moved_to = platform::window_rect().min;
                pulled = moved = false;
                screen = {}; // the taskbar may have moved
            }
        }
        start_mouse = platform::window_rect().min + input::mouse_in_window(); // the mouse may be further by now
        asked = ours = false;
    }
    preview();
    if (const int edges = resizing ? resizing : over) {
        const bool x = edges & (edge_left | edge_right), y = edges & (edge_top | edge_bottom);
        ui::cursor = !y ? ui::cursor_resize_x : !x ? ui::cursor_resize_y : (edges & edge_left ? 1 : 0) == (edges & edge_top ? 1 : 0) ? ui::cursor_resize_down : ui::cursor_resize_up;
    }
}

static const celosia::ui::t_kept kept(dragging, grabbed, asked, ours, over, resizing, start, start_mouse, resized_to, moved, own_size, screen, place, at_place, maximizes, preview_shown, moved_scale, moved_to, pulled);
