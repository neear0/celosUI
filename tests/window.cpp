#include "../ui/ui.h"

#include <cstdlib>
#ifdef _WIN32
#include <Windows.h>
#endif

// checks a real window: its size, maximized and full screen, and moving and resizing it with the real mouse. it takes the
// mouse for a few seconds, so it's only built with CELOSUI_WINDOW_TESTS. on linux it needs xdotool and a window manager

using namespace celosia;

static int broken = 0;

static void report(bool ok, const std::string& what) {
    const ImRect rect = platform::window_rect();
    printf("%-8s %s (%.0f,%.0f %.0fx%.0f)\n", ok ? "ok" : "BROKEN", what.c_str(), rect.Min.x, rect.Min.y, rect.GetWidth(), rect.GetHeight());
    fflush(stdout);
    broken += !ok;
}

static void draw() {
    window::begin("window checks", ImVec2(0.f, 0.f), ui::size);
    render::background();
    render::titlebar();
    window::end();
}

static bool run(const std::function<bool()>& until, float seconds = 3.f) { // frames until it's true, false when it never is
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count() < seconds) {
        if (!platform::poll())
            return false;
        ui::render(draw);
        if (until())
            return true;
    }
    return false;
}

#ifdef _WIN32
static void draw_square() { // on the window's see-through background
    window::begin("window checks", ImVec2(0.f, 0.f), ui::size);
    core::drawlist()->AddRectFilled(ImVec2(100.f, 100.f), ImVec2(200.f, 200.f), IM_COL32(0, 255, 0, 255));
    window::end();
}

static COLORREF on_screen(ImVec2 pos) {
    const HDC screen = GetDC(nullptr);
    const COLORREF color = GetPixel(screen, (int)pos.x, (int)pos.y);
    ReleaseDC(nullptr, screen);
    return color;
}

static bool shows_square_over_red() { // on the screen, the background tints what's behind the window
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::seconds(3) && platform::poll()) {
        ui::render(draw_square);
        const ImVec2 corner = platform::window_rect().Min;
        const COLORREF outside = on_screen(corner + ImVec2(300.f, 300.f));
        if (on_screen(corner + ImVec2(150.f, 150.f)) == RGB(0, 255, 0) && GetRValue(outside) >= GetGValue(outside) + 50 && GetRValue(outside) >= GetBValue(outside) + 50)
            return true;
    }
    const ImVec2 corner = platform::window_rect().Min;
    printf("         on the screen: %06lx in the square, %06lx next to it\n", on_screen(corner + ImVec2(150.f, 150.f)), on_screen(corner + ImVec2(300.f, 300.f)));
    return false;
}
#endif

static void settle() { run([] { return false; }, 0.3f); }

static bool close_to(ImVec2 a, ImVec2 b) { return fabsf(a.x - b.x) <= 1.f && fabsf(a.y - b.y) <= 1.f; }
static bool close_to(ImRect a, ImRect b) { return close_to(a.Min, b.Min) && close_to(a.Max, b.Max); }
static bool is(platform::e_window_state state) { return platform::window_state() == state && close_to(platform::window_rect().GetSize(), ui::size) && close_to(ui::size, ui::display_size); }

static void mouse_to(ImVec2 pos) { // on the screen
#ifdef _WIN32
    SetCursorPos((int)pos.x, (int)pos.y);
    mouse_event(MOUSEEVENTF_MOVE, 0, 0, 0, 0);
#else
    if (std::system(("xdotool mousemove " + std::to_string((int)pos.x) + " " + std::to_string((int)pos.y)).c_str()))
        printf("xdotool didn't work\n");
#endif
    run([] { return false; }, 0.1f);
}

static void mouse_button(bool down) {
#ifdef _WIN32
    mouse_event(down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
#else
    if (std::system(down ? "xdotool mousedown 1" : "xdotool mouseup 1"))
        printf("xdotool didn't work\n");
#endif
    run([] { return false; }, 0.05f);
}

static void pull(ImVec2 from, ImVec2 by) {
    mouse_to(from);
    mouse_button(true);
    for (int i = 1; i <= 4; i++)
        mouse_to(from + by * (i / 4.f));
    mouse_button(false);
    settle();
}

int main() {
#ifdef _WIN32
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
    initialize::context();
    platform::resizable = true;
    int messages = 0;
    platform::on_message = [&](unsigned int, uintptr_t, intptr_t, intptr_t&) { messages++; return false; };
    if (!platform::create("CelosUI window checks", ImVec2(100.f, 100.f), ImVec2(500.f, 400.f))) {
        printf("there's no window to check, skipped\n");
        return 77;
    }
    initialize::fonts();
    settle();
    report(is(platform::window_normal) && close_to(ui::size, ImVec2(500.f, 400.f) * style::scale), "a window opens at its size");
#ifdef _WIN32
    report(messages > 0, "on_message sees windows' messages");
    platform::set_blur(false);
    WNDCLASSW red = {};
    red.lpfnWndProc = DefWindowProcW;
    red.hInstance = GetModuleHandle(nullptr);
    red.hbrBackground = CreateSolidBrush(RGB(255, 0, 0));
    red.lpszClassName = L"red";
    RegisterClassW(&red);
    const HWND behind = CreateWindowExW(WS_EX_TOPMOST, red.lpszClassName, L"", WS_POPUP, 50, 50, 700, 600, nullptr, nullptr, red.hInstance, nullptr);
    SetWindowPos(behind, (HWND)platform::native_window(), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    report(shows_square_over_red(), "what it draws is on the screen, and what's behind shows through the rest");
    DestroyWindow(behind);
    UnregisterClassW(red.lpszClassName, red.hInstance);
    DeleteObject(red.hbrBackground);
    platform::set_blur(true);
#endif

    ui::size = ImVec2(600.f, 450.f);
    report(run([] { return close_to(platform::window_rect().GetSize(), ImVec2(600.f, 450.f)); }) && is(platform::window_normal), "changing ui::size resizes the window");
    platform::set_window_rect(ImRect(150.f, 120.f, 700.f, 520.f));
    report(run([] { return close_to(platform::window_rect(), ImRect(150.f, 120.f, 700.f, 520.f)); }), "it can be placed");
    settle();
    const ImRect rect = platform::window_rect();

    platform::maximize();
    report(run([&] { return is(platform::window_maximized) && ui::size.x > rect.GetWidth() && ui::size.y > rect.GetHeight(); }), "it's maximized");
    settle();
    const ImRect maximized = platform::window_rect();
    platform::fullscreen();
    report(run([] { return is(platform::window_fullscreen) && close_to(ui::size, platform::screen_size()); }), "full screen is all of the screen");
    settle();
    platform::restore();
    report(run([&] { return is(platform::window_maximized) && close_to(platform::window_rect(), maximized); }), "and goes back to maximized");
    settle();
    platform::restore();
    report(run([&] { return is(platform::window_normal) && close_to(platform::window_rect(), rect); }), "which goes back to its own size and place");
    settle();
    platform::minimize();
    report(run([] { return ui::display_size.x == 0.f; }), "a minimized window has no size");
    report(close_to(ui::size, rect.GetSize()), "but the ui keeps its own");
    platform::restore();
    report(run([&] { return is(platform::window_normal) && close_to(platform::window_rect(), rect); }), "and it comes back");
    settle();

    const float scale = style::scale;
    style::set_scale(scale * 1.25f);
    report(run([&] { return close_to(platform::window_rect().GetSize(), rect.GetSize() * 1.25f); }), "it follows the scale");
    style::set_scale(scale);
    report(run([&] { return close_to(platform::window_rect().GetSize(), rect.GetSize()); }), "both ways");
    settle();

    // the mouse
    platform::set_window_rect(rect);
    settle();
    const auto expect = [&](ImRect goal, const char* what) {
        report(close_to(platform::window_rect(), goal) && close_to(ui::size, goal.GetSize()), what);
        platform::set_window_rect(rect);
        settle();
    };
    pull(rect.Min + ImVec2(200.f, 20.f), ImVec2(40.f, 60.f));
    expect(ImRect(rect.Min + ImVec2(40.f, 60.f), rect.Max + ImVec2(40.f, 60.f)), "the titlebar moves it");
    pull(ImVec2(rect.Max.x - 2.f, rect.Min.y + 200.f), ImVec2(80.f, 30.f));
    expect(ImRect(rect.Min, rect.Max + ImVec2(80.f, 0.f)), "the right edge makes it wider");
    pull(rect.Min + ImVec2(2.f, 2.f), ImVec2(-60.f, -40.f));
    expect(ImRect(rect.Min - ImVec2(60.f, 40.f), rect.Max), "the top left corner pulls both, the others stay");
    pull(rect.Max - ImVec2(2.f, 2.f), ImVec2(-500.f, -500.f));
    expect(ImRect(rect.Min, rect.Min + platform::min_size * style::scale), "not smaller than its smallest size");

    mouse_to(rect.Min + ImVec2(200.f, 20.f));
    for (int i = 0; i < 2; i++) {
        mouse_button(true);
        mouse_button(false);
    }
    report(run([] { return is(platform::window_maximized); }), "a double click on the titlebar maximizes it");
    settle();
    const ImVec2 held(maximized.Min.x + maximized.GetWidth() * 0.5f, maximized.Min.y + 20.f);
    pull(held, ImVec2(30.f, 100.f));
    const ImRect now = platform::window_rect();
    report(is(platform::window_normal) && close_to(now.GetSize(), rect.GetSize()) && fabsf(now.GetCenter().x - held.x - 30.f) <= 2.f && fabsf(now.Min.y - maximized.Min.y - 100.f) <= 2.f, "pulling it down brings its own size back, under the mouse");

    // dropped at the screen's edges
    const platform::t_screen screen = platform::screen_at(rect.Min);
    const ImVec2 center(IM_TRUNC(screen.work.GetCenter().x), IM_TRUNC(screen.work.GetCenter().y));
    const auto drop = [&](ImVec2 at, ImRect goal, const char* what) {
        platform::set_window_rect(rect);
        settle();
        const ImVec2 from = rect.Min + ImVec2(200.f, 20.f);
        pull(from, at - from);
        report(close_to(platform::window_rect(), goal) && close_to(ui::size, goal.GetSize()), what);
    };
    drop(ImVec2(screen.all.Max.x - 1.f, screen.all.GetCenter().y), ImRect(ImVec2(center.x, screen.work.Min.y), screen.work.Max), "dropped at the right edge it fills that half");
    drop(ImVec2(screen.all.Min.x, screen.all.Min.y + 5.f), ImRect(screen.work.Min, center), "in the top left corner a quarter");
    drop(ImVec2(screen.all.Min.x, screen.all.GetCenter().y), ImRect(screen.work.Min, ImVec2(center.x, screen.work.Max.y)), "at the left edge that half");
    pull(screen.work.Min + ImVec2(200.f, 20.f), ImVec2(100.f, 100.f));
    report(close_to(platform::window_rect().GetSize(), rect.GetSize()), "pulled away it has its own size again");
    drop(ImVec2(screen.all.GetCenter().x, screen.all.Min.y), maximized, "at the top it's maximized");
    report(is(platform::window_maximized), "really");
    platform::restore();
    run([] { return is(platform::window_normal); });
    platform::set_window_rect(rect);
    settle();

#ifdef _WIN32
    const auto windows_key = [](BYTE key) {
        keybd_event(VK_LWIN, 0, 0, 0);
        keybd_event(key, 0, KEYEVENTF_EXTENDEDKEY, 0);
        keybd_event(key, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
        keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
    };
    mouse_to(rect.Min + ImVec2(200.f, 20.f));
    mouse_button(true); // it has the keyboard then
    mouse_button(false);
    windows_key(VK_UP);
    report(run([] { return is(platform::window_maximized); }) && close_to(platform::window_rect(), maximized), "win+up maximizes it");
    settle();
    windows_key(VK_DOWN);
    report(run([&] { return is(platform::window_normal) && close_to(platform::window_rect(), rect); }), "win+down brings it back");
    settle();
    windows_key(VK_LEFT);
    report(run([&] { return close_to(platform::window_rect(), ImRect(screen.work.Min, ImVec2(center.x, screen.work.Max.y))); }), "win+left snaps it to the left half");
    settle();
    keybd_event(VK_ESCAPE, 0, 0, 0); // windows may offer other windows for the other half
    keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
    settle();
    pull(platform::window_rect().Min + ImVec2(200.f, 20.f), ImVec2(100.f, 100.f));
    report(close_to(platform::window_rect().GetSize(), rect.GetSize()), "and pulling it away gives it its own size");
    platform::set_window_rect(rect);
    settle();
#endif

    // the titlebar's buttons
    style::titlebar::buttons = true;
    const auto press = [](int from_right) {
        const float size = IM_TRUNC(style::titlebar::button_size), gap = IM_TRUNC((style::titlebar::height - size) * 0.5f);
        const ImRect now = platform::window_rect();
        mouse_to(ImVec2(now.Max.x - gap - size * 0.5f - from_right * (size + IM_TRUNC(gap * 0.5f)), now.Min.y + gap + size * 0.5f));
        mouse_button(true);
        mouse_button(false);
    };
    press(1);
    report(run([] { return is(platform::window_maximized); }), "the titlebar's button maximizes it");
    settle();
    press(1);
    report(run([&] { return is(platform::window_normal) && close_to(platform::window_rect(), rect); }), "and brings it back");
    settle();
    press(2);
    report(run([] { return ui::display_size.x == 0.f; }), "another one minimizes it");
    platform::restore();
    report(run([&] { return is(platform::window_normal); }), "it comes back from there");
    settle();

    press(0);
    report(!platform::poll(), "the last one closes it, which ends the loop");
    printf("%d broken\n", broken);
    platform::destroy();
    ImGui::DestroyContext();
    return broken ? 1 : 0;
}
