#include "ui.h"

// the window moves by its titlebar and resizes by its edges. where the system can do that well it takes over once the mouse moves
// (platform::drag()), otherwise both are followed here: windows' own loop for it stops the app while the mouse is held

using celosia::platform::edge_left, celosia::platform::edge_right, celosia::platform::edge_top, celosia::platform::edge_bottom;

static bool dragging = false;
static ImVec2 grabbed;     // where in the window, moving it
static ImVec2 start_mouse; // where on the screen it began
static bool asked = false; // the system, to take it from there
static bool ours = false;  // it left it to us

static int over = 0;       // the edges under the mouse
static int resizing = 0;   // the ones being pulled
static ImRect start;       // the window when that began
static ImRect resized_to;  // what the window was last told

static bool moved = false;  // since it was grabbed
static ImVec2 own_size;     // what a snapped window goes back to when it's pulled away, at scale 1. 0 when it isn't

static bool same(ImVec2 a, ImVec2 b) { return a.x == b.x && a.y == b.y; }

bool celosia::window::over_edge(bool enabled) {
    over = 0;
    if (resizing)
        return true;
    if (!enabled || dragging || !platform::resizable || platform::window_state() != platform::window_normal || input::mouse_down(input::left) && !input::mouse_clicked(input::left))
        return false;
    const ImVec2 mouse = input::mouse_in_window();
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

static void resize(ImVec2 mouse) {
    using namespace celosia;
    const ImVec2 moved = mouse - start_mouse;
    const ImVec2 smallest(ImMin(IM_ROUND(platform::min_size.x * style::scale), start.GetWidth()), ImMin(IM_ROUND(platform::min_size.y * style::scale), start.GetHeight()));
    ImRect rect = start;
    if (resizing & edge_left) rect.Min.x = ImMin(start.Min.x + moved.x, start.Max.x - smallest.x);
    if (resizing & edge_right) rect.Max.x = ImMax(start.Max.x + moved.x, start.Min.x + smallest.x);
    if (resizing & edge_top) rect.Min.y = ImMin(start.Min.y + moved.y, start.Max.y - smallest.y);
    if (resizing & edge_bottom) rect.Max.y = ImMax(start.Max.y + moved.y, start.Min.y + smallest.y);
    own_size = ImVec2(0.f, 0.f);
    if (!same(rect.Min, resized_to.Min) || !same(rect.Max, resized_to.Max))
        platform::set_window_rect(rect);
    resized_to = rect;
}

static ImVec2 size_before_snap() {
    using namespace celosia;
    const ImVec2 size = platform::size_before_snap();
    return size.x > 0.f ? size : ImVec2(IM_ROUND(own_size.x * style::scale), IM_ROUND(own_size.y * style::scale));
}

static celosia::platform::t_screen screen; // the one the mouse was on last
static ImRect place;            // where the window goes when it's let go now
static bool at_place = false;   // it does, the mouse is at the edge of the screen
static bool maximizes = false;  // place is all of the screen
static float preview_shown = 0.f;

// a half of the screen at its left or right edge, a quarter in a corner and all of it at the top. the system only does this
// for a window that it's moving itself
static bool find_place(ImVec2 mouse) {
    using namespace celosia;
    if (!platform::resizable || !platform::snapping || platform::window_state() != platform::window_normal)
        return false;
    if (!screen.all.Contains(mouse))
        screen = platform::screen_at(mouse);
    const bool left = mouse.x <= screen.all.Min.x, right = mouse.x >= screen.all.Max.x - 1.f, top = mouse.y <= screen.all.Min.y;
    if (!screen.snaps || screen.all.GetWidth() <= 0.f || !left && !right && !top)
        return false;
    place = screen.work;
    maximizes = !left && !right;
    if (maximizes)
        return true;
    const float corner = screen.all.GetHeight() * 0.1f;
    const ImVec2 center(IM_TRUNC(place.GetCenter().x), IM_TRUNC(place.GetCenter().y));
    (left ? place.Max.x : place.Min.x) = center.x;
    if (mouse.y < screen.all.Min.y + corner)
        place.Max.y = center.y;
    else if (mouse.y >= screen.all.Max.y - corner)
        place.Min.y = center.y;
    return true;
}

static void snap() { // it was let go
    using namespace celosia;
    if (!find_place(platform::cursor_pos()) && !at_place) // the mouse may have slipped off the edge since the preview showed
        return;
    if (maximizes)
        platform::maximize();
    else {
        own_size = platform::window_rect().GetSize() / style::scale;
        platform::set_window_rect(place);
    }
    preview_shown = 0.f; // the window takes its place
    platform::show_preview({});
}

static float moved_scale = 1.f; // of the monitor it's on, the place it's held by grows along
static ImVec2 moved_to;
static bool pulled = false;     // off a maximized window

static void preview() {
    using namespace celosia;
    if (!at_place && preview_shown == 0.f)
        return;
    const style::t_look::t_snap& look = style::themes::active.snap;
    preview_shown = animations::functions::calc_smooth(preview_shown, at_place ? 1.f : 0.f, look.speed);
    const float gap = IM_ROUND(look.gap * style::scale);
    platform::t_preview preview;
    preview.rect = ImRect(place.Min + ImVec2(gap, gap), place.Max - ImVec2(gap, gap));
    preview.fill = look.fill;
    preview.border = look.border;
    preview.border_size = IM_ROUND(look.border_size * style::scale);
    preview.rounding = look.rounding * style::scale;
    preview.opacity = preview.fill >> 24 || preview.border >> 24 ? preview_shown : 0.f;
    platform::show_preview(preview);
}

// the corners' pixels by how far they are from the curve, inside is below 0
std::vector<uint32_t> celosia::platform::preview_corners(const t_preview& preview, int* corner) {
    const ImVec2 half = preview.rect.GetSize() * 0.5f;
    const float rounding = ImClamp(preview.rounding, 0.f, ImMin(half.x, half.y));
    *corner = ImMax(0, (int)ImMin(ceilf(ImMax(rounding, preview.border_size)), ImMin(half.x, half.y) - 0.5f));
    const int size = *corner * 2 + 1;
    const ImVec4 fill = ImGui::ColorConvertU32ToFloat4(preview.fill), border = ImGui::ColorConvertU32ToFloat4(preview.border);
    std::vector<uint32_t> pixels((size_t)size * size);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            const ImVec2 to_curve(rounding - ImMin(x, size - 1 - x) - 0.5f, rounding - ImMin(y, size - 1 - y) - 0.5f);
            const float outside = sqrtf(ImLengthSqr(ImVec2(ImMax(to_curve.x, 0.f), ImMax(to_curve.y, 0.f)))) + ImMin(ImMax(to_curve.x, to_curve.y), 0.f) - rounding;
            const float all = ImSaturate(0.5f - outside), inner = ImSaturate(0.5f - outside - preview.border_size);
            const float with_border = border.w * (all - inner), with_fill = fill.w * inner;
            const auto channel = [&](float of_border, float of_fill) { return (uint32_t)((of_border * with_border + of_fill * with_fill) * 255.f + 0.5f); };
            pixels[(size_t)y * size + x] = channel(1.f, 1.f) << 24 | channel(border.x, fill.x) << 16 | channel(border.y, fill.y) << 8 | channel(border.z, fill.z);
        }
    return pixels;
}

static void move(ImVec2 mouse) {
    using namespace celosia;
    if (platform::window_state() == platform::window_maximized) { // it comes back to its own size once it's pulled away, under the mouse
        ui::animate(); // the system may take a while
        if (pulled || ImLengthSqr(mouse - grabbed - moved_to) < 25.f * style::scale * style::scale)
            return;
        pulled = true;
        grabbed.x /= ui::size.x; // as far along the titlebar as it was
        platform::restore();
        return;
    }
    if (pulled) {
        pulled = false;
        grabbed.x = IM_ROUND(grabbed.x * platform::window_rect().GetWidth());
        moved_to = ImVec2(-FLT_MAX, -FLT_MAX);
    }
    if (const ImVec2 size = size_before_snap(); size.x > 0.f) { // the same for one that's snapped
        if (ImLengthSqr(mouse - grabbed - moved_to) < 25.f * style::scale * style::scale)
            return;
        grabbed.x = IM_ROUND(grabbed.x / ui::size.x * size.x);
        own_size = ImVec2(0.f, 0.f);
        moved = true;
        moved_to = mouse - grabbed;
        platform::set_window_rect(ImRect(moved_to, moved_to + size));
        return;
    }
    if (moved_scale != style::scale) {
        grabbed *= style::scale / moved_scale;
        moved_scale = style::scale;
    }
    const ImVec2 pos = mouse - grabbed; // on the screen, the window moves under the mouse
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
    const ImVec2 mouse = platform::cursor_pos();
    ImVec2 from = start_mouse;
    if (!asked && !same(mouse, from)) {
        asked = true;
        if (ImLengthSqr(mouse - from) > 32.f * 32.f) { // in a single frame. gnome doesn't take it then, and kde puts the mouse back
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
        else if (platform::window_state() != platform::window_fullscreen && ImRect(0.f, 0.f, ui::size.x, style::titlebar::height).Contains(input::mouse_in_window())) {
            if (platform::resizable && input::mouse_clicks(input::left) == 2)
                platform::window_state() == platform::window_maximized ? platform::restore() : platform::maximize();
            else {
                dragging = true;
                grabbed = input::mouse_in_window();
                moved_scale = style::scale;
                moved_to = platform::window_rect().Min;
                pulled = moved = false;
                screen = {}; // the taskbar may have moved
            }
        }
        start_mouse = platform::window_rect().Min + input::mouse_in_window(); // the mouse may be further by now
        asked = ours = false;
    }
    preview();
    if (const int edges = resizing ? resizing : over) {
        const bool x = edges & (edge_left | edge_right), y = edges & (edge_top | edge_bottom);
        ui::cursor = !y ? ui::cursor_resize_x : !x ? ui::cursor_resize_y : (edges & edge_left ? 1 : 0) == (edges & edge_top ? 1 : 0) ? ui::cursor_resize_down : ui::cursor_resize_up;
    }
}

static const celosia::ui::t_kept kept(dragging, grabbed, asked, ours, over, resizing, start, start_mouse, resized_to, moved, own_size, screen, place, at_place, maximizes, preview_shown, moved_scale, moved_to, pulled);
