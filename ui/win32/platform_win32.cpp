#include "../win32/ui_win32.h"
#include "../system/given.h"
#include <atomic>
#include <optional>
#include <utility>

// celosia::platform on top of the Win32 windows and D3D11 device in this folder

// the window being worked with, each has its own of these (listed at the end)
static HWND hwnd = nullptr;
static t_vec2 client_size; // from the window's events, 0 while it's minimized. the frame's off-screen
static std::optional<t_rect> goes_to; // another size, client_size is that already. the window changes right before its first frame shows, or it would be seen with one that doesn't fit
static celosia::platform::e_window_state state = celosia::platform::window_normal;
static celosia::platform::e_window_state before_full = celosia::platform::window_normal;
static t_rect normal_rect; // while it's maximized or full screen, the size is at scale 1
static UINT window_dpi = USER_DEFAULT_SCREEN_DPI;
static bool visible = false; // it's shown along with its first frame, so it's never seen empty
static bool in_front = false; // with that one it also comes to the front, see set_shown()
static float shows_for = 1.f / 60.f; // a frame, on the monitor the window opened on
static bool blurred = false; // the desktop behind it
static bool takes_text = true; // set_text_input(), a new window has the input method on
static t_rect takes_text_at;

static std::vector<HWND> opened; // all of them, the one that was in front last is at the end
static std::atomic<HWND> wakes = nullptr; // one of them, wake() comes from other threads
static bool composed = false; // the windows only show what goes through directcomposition, see d3d::composed()
static bool blur = false; // set_blur()
static HWINEVENTHOOK foreground_hook = nullptr;

static void set_frame(bool on) { // the system only snaps and maximizes a window with a frame. it's never seen, wnd_proc() gives all of the window to the ui
    const LONG_PTR frame = WS_THICKFRAME | WS_MAXIMIZEBOX, style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, on ? style | frame : style & ~frame);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

static t_rect placement() { // where it goes back to from being maximized or snapped
    WINDOWPLACEMENT place = { sizeof(place) };
    MONITORINFO monitor = { sizeof(monitor) };
    if (!GetWindowPlacement(hwnd, &place) || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        return celosia::platform::window_rect();
    const RECT& r = place.rcNormalPosition; // from the corner of the work area
    const t_vec2 offset((float)(monitor.rcWork.left - monitor.rcMonitor.left), (float)(monitor.rcWork.top - monitor.rcMonitor.top));
    return t_rect(t_vec2((float)r.left, (float)r.top) + offset, t_vec2((float)r.right, (float)r.bottom) + offset);
}

static void place(t_rect rect) { // now
    goes_to.reset();
    SetWindowPos(hwnd, nullptr, (int)rect.min.x, (int)rect.min.y, (int)rect.width(), (int)rect.height(), SWP_NOZORDER | SWP_NOACTIVATE);
}

static void arrive() {
    if (goes_to)
        place(*goes_to);
}

void celosia_win32::window::resized(t_vec2 size, bool maximized) {
    goes_to.reset(); // the system knows better
    client_size = size;
    if (!hwnd || size.x <= 0.f || state == celosia::platform::window_fullscreen)
        return;
    if (maximized && state == celosia::platform::window_normal) { // by maximize(), or by the system's own ways to
        const t_rect rect = placement();
        normal_rect = t_rect(rect.min, rect.min + rect.size() / celosia::style::scale);
    }
    state = maximized ? celosia::platform::window_maximized : celosia::platform::window_normal;
}

void celosia_win32::window::hidden(bool now) {
    RECT area = {};
    if (!now)
        GetClientRect(hwnd, &area);
    client_size = t_vec2((float)area.right, (float)area.bottom);
}

void celosia_win32::window::to_front(HWND hwnd) {
    if (std::erase(opened, hwnd))
        opened.push_back(hwnd);
}

RECT celosia_win32::window::client_area(HWND hwnd, const RECT& window) {
    MONITORINFO monitor = { sizeof(monitor) }; // a maximized window's frame is past the edges of the screen
    if (state != celosia::platform::window_fullscreen && IsZoomed(hwnd) && GetMonitorInfoW(MonitorFromRect(&window, MONITOR_DEFAULTTONEAREST), &monitor))
        return monitor.rcWork;
    return window;
}

void celosia_win32::window::rescaled(UINT dpi, t_vec2 pos) {
    if (dpi == window_dpi)
        return;
    celosia::style::set_scale(celosia::style::scale * dpi / window_dpi);
    window_dpi = dpi;
    if (state == celosia::platform::window_normal)
        place(t_rect(pos, pos + celosia::ui::size));
    else
        refit();
}

void celosia_win32::window::refit() { // the monitor it's on, without the taskbar unless it's full screen
    MONITORINFO monitor = { sizeof(monitor) };
    if (state == celosia::platform::window_normal || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        return;
    const RECT& r = state == celosia::platform::window_fullscreen ? monitor.rcMonitor : monitor.rcWork;
    place(t_rect((float)r.left, (float)r.top, (float)r.right, (float)r.bottom));
}

static bool create_renderer() { return celosia_win32::renderer::create() && celosia_win32::effect_renderer::create(); } // on the device, for all windows

static bool create_window(const char* title, t_vec2 pos, t_vec2 size, float zoom, HWND owner, celosia::ui::t_state* its_state) { // hidden, size is at scale 1
    using namespace celosia;
    if (!celosia_win32::d3d::create_frames(size)) // before the window, which has to be made for them
        return false;
    const bool in_the_middle = pos.x == FLT_MAX;
    t_rect work;
    if (in_the_middle) {
        POINT mouse = {};
        GetCursorPos(&mouse);
        work = platform::screen_at(t_vec2((float)mouse.x, (float)mouse.y)).work;
        pos = work.min;
    }
    composed = celosia_win32::d3d::composed();
    hwnd = celosia_win32::window::create(celosia_win32::wide(title).c_str(), pos, size, (platform::topmost ? WS_EX_TOPMOST : 0) | (composed ? WS_EX_NOREDIRECTIONBITMAP : WS_EX_LAYERED), owner, its_state);
    if (!hwnd)
        return false;
    opened.push_back(hwnd);
    // the scale of the monitor it opened on, 1 unless the process is dpi aware (main.cpp makes it so). set_scale() takes
    // ui::size along with the other sizes, the window and the swapchain follow it
    ui::size = size * style::scale;
    window_dpi = GetDpiForWindow(hwnd);
    style::set_scale((float)window_dpi / USER_DEFAULT_SCREEN_DPI * zoom);
    if (in_the_middle)
        pos += larger(t_vec2(), (work.size() - ui::size) * 0.5f);
    SetWindowPos(hwnd, nullptr, (int)pos.x, (int)pos.y, (int)ui::size.x, (int)ui::size.y, SWP_NOZORDER | SWP_NOACTIVATE);
    MONITORINFOEXW monitor = {};
    monitor.cbSize = sizeof(monitor);
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &monitor) && EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1)
        shows_for = 1.f / (float)mode.dmDisplayFrequency;
    return celosia_win32::d3d::show_frames(hwnd);
}

static void follow_blur() { // 4 is acrylic blur behind the window, 0 turns it off
    const bool now = blur && celosia::style::themes::active.effects.glass > 0.f;
    if (blurred != now)
        celosia_win32::window::enable_blur(hwnd, now ? 4 : 0);
    blurred = now;
}

static void wear(WPARAM which, HICON icon) {
    if (const HICON before = (HICON)SendMessageW(hwnd, WM_SETICON, which, (LPARAM)icon))
        DestroyIcon(before);
}

static void wear_icon() { // in the taskbar, and when the user goes through the windows
    const auto as_large_as = [](int metric) {
        const int size = GetSystemMetricsForDpi(metric, window_dpi);
        return celosia::platform::icon.rgba.empty() ? celosia_win32::own_icon(size) : celosia_win32::as_icon(celosia::platform::icon, size);
    };
    wear(ICON_BIG, as_large_as(SM_CXICON));
    wear(ICON_SMALL, as_large_as(SM_CXSMICON));
}

void celosia::platform::set_icon(const t_icon& to) {
    icon = to;
    if (on_screen())
        windows::each([] { wear_icon(); });
}

static void finish_window() {
    wear_icon();
    if (!composed)
        celosia_win32::window::enable_transparency(hwnd);
    follow_blur();
    if (celosia::platform::resizable) {
        const DWMNCRENDERINGPOLICY policy = DWMNCRP_DISABLED; // no shadow
        DwmSetWindowAttribute(hwnd, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy));
        const DWORD corners = 1; // DWMWCP_DONOTROUND for DWMWA_WINDOW_CORNER_PREFERENCE, the ui rounds its own. only windows 11 has it
        celosia_win32::window::layouts = SUCCEEDED(DwmSetWindowAttribute(hwnd, 33, &corners, sizeof(corners)));
        set_frame(true);
    }
}

static void show_window() {
    if (std::exchange(visible, true) || IsWindowVisible(hwnd)) // maximize() before the first frame already showed it
        return;
    celosia_win32::d3d::finish(); // or it's empty for as long as the first frame takes
    const bool again = std::exchange(in_front, false);
    ShowWindow(hwnd, celosia::windows::is_first() && !again ? SW_SHOWDEFAULT : SW_SHOW);
    UpdateWindow(hwnd);
    if (again)
        SetForegroundWindow(hwnd);
}

void celosia::platform::set_shown(bool shown) {
    if (!hwnd)
        return;
    if (!shown && std::exchange(visible, false))
        ShowWindow(hwnd, SW_HIDE);
    in_front = shown;
}

static void raise(HWND window) { // over all others that stay above the rest, without taking the focus
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

// another app's window can only get above one that stays above the rest when it comes to the front, windows says so between two poll()s
static void CALLBACK other_in_front(HWINEVENTHOOK, DWORD, HWND window, LONG, LONG, DWORD, DWORD) {
    if (std::find(opened.begin(), opened.end(), window) != opened.end())
        return;
    for (const HWND own : std::vector<HWND>(opened)) // each gets above the ones before
        if (GetWindowLongPtrW(own, GWL_EXSTYLE) & WS_EX_TOPMOST)
            raise(own);
}

bool celosia::platform::create(const char* title, t_vec2 pos, t_vec2 size) {
    windows::start();
    opened_as = title;
    const bool was_maximized = windows::put_back("", resizable, &pos, &size);
    if (!celosia_win32::d3d::create_device(true) || !create_window(title, pos, size, 1.f, nullptr, nullptr) || !create_renderer()) {
        destroy(); // undoes whatever got made so far
        return false;
    }
    wakes = hwnd;
    celosia_win32::ui_automation::refresh_preferences();
    set_blur(style::window::background == style::window::blur);
    finish_window();
    if (topmost)
        foreground_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, other_in_front, 0, 0, WINEVENT_OUTOFCONTEXT);
    if (was_maximized)
        maximize();
    return true;
}

bool celosia::platform::create_offscreen(t_vec2 size) {
    client_size = size;
    ui::size = size;
    style::window::background = style::window::shader;
    if (!celosia_win32::d3d::create_device(false) || !celosia_win32::d3d::create_canvas(size) || !create_renderer()) {
        destroy();
        return false;
    }
    return true;
}

bool celosia::platform::resize_offscreen(t_vec2 size) {
    if (hwnd || size.x < 1.f || size.y < 1.f)
        return false;
    if (size.x == client_size.x && size.y == client_size.y)
        return true;
    celosia_win32::d3d::destroy_frames();
    client_size = size;
    ui::redraw();
    return celosia_win32::d3d::create_canvas(size);
}

bool celosia::platform::open_window(const char* title, t_vec2 pos, t_vec2 size, float zoom, bool apart, ui::t_state* its_state) {
    if (device_lost) // the first one's next frame makes it again, this one is tried again after it
        return false;
    if (!on_screen()) {
        client_size = ui::size = t_vec2(rounded(size.x * style::scale), rounded(size.y * style::scale));
        return celosia_win32::d3d::create_canvas(client_size);
    }
    const HWND first = [] { const ui::meanwhile in(nullptr); return hwnd; }();
    if (!create_window(title, pos, size, zoom, apart ? nullptr : first, its_state)) {
        close_window();
        return false;
    }
    finish_window();
    return true;
}

void celosia::platform::close_window() {
    celosia_win32::effect_renderer::destroy_backdrop();
    celosia_win32::d3d::destroy_frames();
    if (!hwnd)
        return;
    show_preview({}); // it may be held somewhere
    celosia_win32::ui_automation::destroy(hwnd);
    wear(ICON_BIG, nullptr);
    wear(ICON_SMALL, nullptr);
    std::erase(opened, hwnd);
    celosia_win32::window::destroy(hwnd);
    hwnd = nullptr;
    state = window_normal;
    goes_to.reset();
    blurred = visible = in_front = false;
    takes_text = true;
    takes_text_at = {};
}

void celosia::platform::set_title(const char* title) {
    if (hwnd)
        SetWindowTextW(hwnd, celosia_win32::wide(title).c_str());
}

bool celosia::platform::on_screen() { return !opened.empty(); }
float celosia::platform::frame_time() { return shows_for; }
float celosia::platform::zoom() { return style::scale * USER_DEFAULT_SCREEN_DPI / (float)window_dpi; }
bool celosia::platform::ready(float seconds) { return celosia_win32::d3d::ready(seconds); }

bool celosia_win32::wait(HANDLE object, float seconds, bool messages) {
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
#endif
    static const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); // null before windows 10 1803
    HANDLE objects[2];
    DWORD count = 0, timeout = (DWORD)(seconds * 1000.f);
    if (object)
        objects[count++] = object;
    LARGE_INTEGER due;
    due.QuadPart = (LONGLONG)(seconds * -1e7f);
    if (timer && due.QuadPart < 0 && seconds < 0.05f && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) { // nobody notices when a longer one is late, and the cpu sleeps better without a timer
        objects[count++] = timer;
        timeout = INFINITE;
    }
    return MsgWaitForMultipleObjectsEx(count, objects, timeout, messages ? QS_ALLINPUT : 0, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0 && object;
}

static bool key_waits() { // the next one, until it's known where it goes (input::settled()). input methods see a key once it's taken from the queue, and a password isn't for them
    MSG key;
    if (!PeekMessageW(&key, nullptr, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE) || key.lParam & 1 << 30) // that was down before: it repeats, or it's let go of
        return false;
    if ((key.message == WM_KEYDOWN || key.message == WM_SYSKEYDOWN) && (key.wParam == VK_SHIFT || key.wParam == VK_CONTROL || key.wParam == VK_MENU))
        return false;
    bool settled = true;
    celosia::windows::each([&] { settled &= !celosia::input::focused() || celosia::input::settled(); });
    return !settled;
}

void celosia::platform::handle_events(float seconds) {
    if (seconds > 0.f)
        celosia_win32::wait(nullptr, seconds, true);
    MSG msg;
    const auto next = [&](UINT from, UINT to) { return PeekMessageW(&msg, nullptr, from, to, PM_REMOVE) != 0; };
    while (key_waits() ? next(0, WM_KEYFIRST - 1) || next(WM_KEYLAST + 1, 0xFFFFFFFF) : next(0, 0)) {
        if (msg.message == WM_QUIT) { // the app's PostQuitMessage()
            const ui::meanwhile in(nullptr);
            close();
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void celosia::platform::wake() {
    if (const HWND window = wakes)
        PostMessageW(window, WM_NULL, 0, 0);
}

static std::string offscreen_clipboard, offscreen_selected; // tests don't touch the user's

std::string celosia::platform::clipboard() {
    if (!hwnd)
        return offscreen_clipboard;
    std::string out;
    if (!OpenClipboard(hwnd))
        return out;
    if (const HANDLE data = GetClipboardData(CF_UNICODETEXT))
        if (const wchar_t* text = (const wchar_t*)GlobalLock(data)) {
            const int length = (int)wcsnlen(text, GlobalSize(data) / sizeof(wchar_t));
            out.resize(WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr));
            WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), (int)out.size(), nullptr, nullptr);
            GlobalUnlock(data);
        }
    CloseClipboard();
    return out;
}

void celosia::platform::set_clipboard(const std::string& text) {
    if (!hwnd) {
        offscreen_clipboard = text;
        given::offscreen = { .text = true };
        return;
    }
    std::wstring lines; // other apps expect \r\n
    lines.resize(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0));
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), lines.data(), (int)lines.size());
    for (size_t i = lines.find(L'\n'); i != std::wstring::npos; i = lines.find(L'\n', i + 2))
        lines.insert(i, 1, L'\r');
    const size_t bytes = (lines.size() + 1) * sizeof(wchar_t);
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory)
        return;
    memcpy(GlobalLock(memory), lines.c_str(), bytes);
    GlobalUnlock(memory);
    if (!OpenClipboard(hwnd)) {
        GlobalFree(memory);
        return;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, memory)) // otherwise it's the clipboard's now
        GlobalFree(memory);
    CloseClipboard();
}

std::string celosia::platform::selected() { return hwnd ? std::string() : offscreen_selected; }

void celosia::platform::set_selected(const std::string& text) {
    if (!hwnd)
        offscreen_selected = text;
}

void celosia::platform::set_cursor(ui::e_cursor cursor) {
    if (!hwnd)
        return;
    const LPCTSTR shapes[] = { IDC_ARROW, IDC_IBEAM, IDC_SIZEWE, IDC_SIZENS, IDC_SIZENWSE, IDC_SIZENESW, IDC_HAND };
    static_assert(std::size(shapes) == ui::cursor_count);
    celosia_win32::window::cursor = shapes[cursor];
    if (POINT pos; GetCursorPos(&pos) && WindowFromPoint(pos) == hwnd)
        SetCursor(LoadCursor(nullptr, celosia_win32::window::cursor));
}

void celosia::platform::set_text_input(const t_rect* cursor) {
    if (!hwnd)
        return;
    if (takes_text != (cursor != nullptr)) { // off, the letters an app uses as shortcuts don't start one
        takes_text = cursor != nullptr;
        ImmAssociateContextEx(hwnd, nullptr, takes_text ? IACE_DEFAULT : 0);
    }
    const t_rect& last = takes_text_at;
    if (!takes_text || (cursor->min.x == last.min.x && cursor->min.y == last.min.y && cursor->max.x == last.max.x && cursor->max.y == last.max.y))
        return;
    takes_text_at = *cursor;
    if (const HIMC context = ImmGetContext(hwnd)) {
        const POINT pos = { (LONG)cursor->min.x, (LONG)cursor->min.y };
        COMPOSITIONFORM composition = { CFS_FORCE_POSITION, pos, {} };
        ImmSetCompositionWindow(context, &composition);
        CANDIDATEFORM candidates = { 0, CFS_EXCLUDE, pos, { pos.x, pos.y, (LONG)cursor->max.x, (LONG)cursor->max.y } }; // next to the line, not over it
        ImmSetCandidateWindow(context, &candidates);
        ImmReleaseContext(hwnd, context);
    }
}

void celosia::platform::end_composition() {
    if (!hwnd)
        return;
    if (const HIMC context = ImmGetContext(hwnd)) {
        ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
        ImmReleaseContext(hwnd, context);
    }
}

void celosia::platform::new_frame() {
    if (!device_lost) {
        celosia_win32::d3d::resize(client_size);
        recover_device(); // when that found it's gone
    }
    if (device_lost)
        return;
    if (hwnd)
        follow_blur();
    celosia_win32::effect_renderer::update_backdrop();
}

void celosia::platform::present() {
    if (device_lost)
        return;
    resources::fonts::upload();
    finish_textures(core::draw_data());
    frame_stats.copied_pixels = 0;
    if (measure_gpu)
        celosia_win32::d3d::begin_timer();
    celosia_win32::d3d::begin_frame();
    celosia_win32::effect_renderer::upload_batch();
    if (!celosia_win32::renderer::draw(*core::draw_data())) { // the next frame is drawn as a whole
        celosia_win32::d3d::look_for_loss();
        core::changes::forget();
        ui::redraw();
    }
    if (measure_gpu)
        celosia_win32::d3d::end_timer();
    if (celosia_win32::d3d::swapchain) {
        const core::changes::t_region changed = celosia_win32::d3d::copy_frame();
        if (goes_to && ui::display_size.x == client_size.x && ui::display_size.y == client_size.y) {
            celosia_win32::d3d::finish(); // so the frame follows at once
            arrive();
        }
        if (!composed) // the older way of showing frames drops what a hidden window is given
            show_window();
        celosia_win32::d3d::present(changed);
        show_window();
    }
    else {
        celosia_win32::d3d::device_context->Flush();
        celosia_win32::d3d::look_for_loss();
    }
    celosia_win32::d3d::report_debug_messages();
}

std::vector<unsigned char> celosia::platform::capture() {
    if (celosia_win32::d3d::swapchain || !celosia_win32::d3d::canvas)
        return {};
    D3D11_TEXTURE2D_DESC desc;
    celosia_win32::d3d::canvas->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D* readable = nullptr;
    std::vector<unsigned char> pixels;
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(celosia_win32::d3d::device->CreateTexture2D(&desc, nullptr, &readable))) {
        celosia_win32::d3d::device_context->CopyResource(readable, celosia_win32::d3d::canvas);
        if (SUCCEEDED(celosia_win32::d3d::device_context->Map(readable, 0, D3D11_MAP_READ, 0, &mapped))) {
            pixels.resize((size_t)desc.Width * desc.Height * 4);
            for (UINT y = 0; y < desc.Height; y++)
                memcpy(&pixels[(size_t)y * desc.Width * 4], (const unsigned char*)mapped.pData + (size_t)y * mapped.RowPitch, (size_t)desc.Width * 4);
            celosia_win32::d3d::device_context->Unmap(readable, 0);
        }
        readable->Release();
    }
    return pixels;
}

static void destroy_device() { // with everything on it
    celosia_win32::renderer::destroy();
    celosia_win32::effect_renderer::destroy();
    celosia::windows::each([] {
        celosia_win32::effect_renderer::destroy_backdrop();
        celosia_win32::d3d::destroy_frames();
    });
    celosia_win32::d3d::destroy_device();
}

bool celosia::platform::renew_device() {
    using namespace celosia_win32;
    destroy_device();
    bool made = d3d::create_device(composed) && d3d::composed() == composed; // the windows stay as they are
    windows::each([&made] { made = made && (hwnd ? d3d::create_frames(client_size) && d3d::show_frames(hwnd) : d3d::create_canvas(client_size)); });
    if (!made || !create_renderer())
        return false;
    windows::each([] {
        ui::redraw();
        windows::happened();
    });
    return true;
}

void celosia::platform::destroy() {
    end_parts();
    windows::destroy();
    if (foreground_hook) {
        UnhookWinEvent(foreground_hook);
        foreground_hook = nullptr;
    }
    resources::images::clear();
    resources::fonts::release();
    destroy_textures();
    destroy_device();
    device_lost = false;
    wakes = nullptr;
    close_window();
}

bool celosia::platform::key_held(int key) {
    if (!hwnd) // off-screen, the real keyboard isn't for it
        return false;
    if ((key == keys::mouse_left || key == keys::mouse_right) && GetSystemMetrics(SM_SWAPBUTTON)) // GetAsyncKeyState() reads the physical buttons, keys are the logical ones
        key = key == keys::mouse_left ? keys::mouse_right : keys::mouse_left;
    return GetAsyncKeyState(key) & 0x8000;
}

int celosia::platform::key_with(unsigned int sign, bool* shift) {
    const SHORT found = sign < 0x10000 ? VkKeyScanW((wchar_t)sign) : -1;
    if (found == -1 || HIBYTE(found) & ~1) // it takes more than shift
        return 0;
    *shift = HIBYTE(found) & 1;
    return LOBYTE(found);
}

unsigned int celosia::platform::sign_on(int key) {
    const UINT c = MapVirtualKeyW((UINT)key, MAPVK_VK_TO_CHAR) & 0x7FFFFFFF; // the highest bit is for an accent that waits for its letter
    return c > ' ' ? c : 0;
}

t_vec2 celosia::platform::cursor_pos() {
    if (!hwnd)
        return t_vec2(-FLT_MAX, -FLT_MAX);
    POINT p;
    if (GetCursorPos(&p))
        return t_vec2((float)p.x, (float)p.y);
    return t_vec2(0, 0);
}

t_vec2 celosia::platform::display_size() {
    return hidden() ? t_vec2(0.f, 0.f) : client_size;
}

t_vec2 celosia::platform::framebuffer_scale() { // the window is dpi aware, a unit is a pixel
    return t_vec2(1.f, 1.f);
}

t_rect celosia::platform::window_rect() {
    if (!hwnd)
        return t_rect(t_vec2(0.f, 0.f), client_size);
    if (goes_to)
        return *goes_to;
    RECT r;
    GetWindowRect(hwnd, &r);
    if (IsZoomed(hwnd) && !IsIconic(hwnd)) { // without the frame past the screen's edges
        GetClientRect(hwnd, &r);
        MapWindowPoints(hwnd, nullptr, (POINT*)&r, 2);
    }
    return t_rect((float)r.left, (float)r.top, (float)r.right, (float)r.bottom);
}

t_vec2 celosia::platform::screen_size() {
    return t_vec2((float)GetSystemMetrics(SM_CXSCREEN), (float)GetSystemMetrics(SM_CYSCREEN));
}

celosia::platform::t_screen celosia::platform::screen_at(t_vec2 pos) {
    t_screen screen;
    MONITORINFO monitor = { sizeof(monitor) };
    if (GetMonitorInfoW(MonitorFromPoint({ (LONG)pos.x, (LONG)pos.y }, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const RECT& all = monitor.rcMonitor, &work = monitor.rcWork;
        screen.all = t_rect((float)all.left, (float)all.top, (float)all.right, (float)all.bottom);
        screen.work = t_rect((float)work.left, (float)work.top, (float)work.right, (float)work.bottom);
    }
    BOOL snaps = TRUE;
    if (SystemParametersInfoW(SPI_GETWINARRANGING, 0, &snaps, 0))
        screen.snaps = snaps;
    return screen;
}

t_vec2 celosia::platform::size_before_snap() { // windows remembers another size for it than it has
    if (!hwnd || goes_to || state != window_normal || !resizable)
        return t_vec2(0.f, 0.f);
    const t_vec2 size = placement().size(), now = window_rect().size();
    return size.x != now.x || size.y != now.y ? size : t_vec2(0.f, 0.f);
}

void celosia::platform::move(t_vec2 pos) {
    arrive();
    if (hwnd)
        SetWindowPos(hwnd, nullptr, (int)pos.x, (int)pos.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void celosia::platform::resize(t_vec2 size) {
    const t_vec2 pos = window_rect().min;
    if (state == window_normal && client_size.x > 0.f)
        set_window_rect(t_rect(pos, pos + size));
}

bool celosia::platform::drag(int, t_vec2) { return false; }

void celosia::platform::set_window_rect(t_rect rect) {
    if (!hwnd)
        return;
    const t_vec2 size(whole(rect.width()), whole(rect.height()));
    rect.min = t_vec2(whole(rect.min.x), whole(rect.min.y));
    rect.max = rect.min + size;
    if (!composed || state != window_normal || client_size.x <= 0.f || !goes_to && size.x == client_size.x && size.y == client_size.y) {
        place(rect);
        return;
    }
    goes_to = rect;
    client_size = size;
    ui::redraw(); // the next frame is due now
    windows::happened();
}

celosia::platform::e_window_state celosia::platform::window_state() { return state; }

static void change_state(celosia::platform::e_window_state to) {
    using namespace celosia;
    if (!hwnd || state == to)
        return;
    arrive();
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    if (to == platform::window_maximized && state == platform::window_normal) {
        ShowWindow(hwnd, SW_MAXIMIZE); // resized() does the rest
        return;
    }
    if (state == platform::window_normal) {
        const t_rect rect = platform::window_rect();
        normal_rect = t_rect(rect.min, rect.min + rect.size() / style::scale);
    }
    state = to;
    if (platform::resizable)
        set_frame(state != platform::window_fullscreen); // full screen there's nothing to snap
    if (state != platform::window_normal)
        celosia_win32::window::refit();
    else {
        if (IsZoomed(hwnd))
            ShowWindow(hwnd, SW_RESTORE);
        const t_vec2 size = normal_rect.size() * style::scale;
        platform::set_window_rect(t_rect(normal_rect.min, normal_rect.min + t_vec2(rounded(size.x), rounded(size.y))));
    }
}

void celosia::platform::maximize() {
    if (resizable && state == window_normal)
        change_state(window_maximized);
}

void celosia::platform::fullscreen() {
    if (state != window_fullscreen)
        before_full = state;
    change_state(window_fullscreen);
}

void celosia::platform::restore() {
    if (hwnd && IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    else
        change_state(state == window_fullscreen ? before_full : window_normal);
}

void celosia::platform::minimize() {
    arrive();
    if (hwnd && !hidden())
        ShowWindow(windows::stays_above() ? GetWindow(hwnd, GW_OWNER) : hwnd, SW_MINIMIZE); // the one it stays above takes it along
}

void celosia::platform::focus() {
    if (hidden())
        return show();
    if (!hwnd)
        return;
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
}

void celosia::platform::attention() {
    FLASHWINFO flashes = { sizeof(flashes), hwnd, FLASHW_TRAY | FLASHW_TIMERNOFG, 3, 0 };
    if (hwnd)
        FlashWindowEx(&flashes);
}

void celosia::platform::show_preview(const t_preview& preview) {
    if (hwnd)
        celosia_win32::window::show_preview(hwnd, preview);
}

void* celosia::platform::native_window() { return hwnd; }

void celosia::platform::bring_to_top() {
    if (hwnd && topmost)
        raise(hwnd);
}

bool celosia::platform::blur_supported() {
    return on_screen(); // there's no desktop behind an off-screen frame
}

void celosia::platform::set_blur(bool enabled) { blur = enabled; } // each window follows with its next frame

void* celosia::platform::make_texture(const unsigned char* pixels, int width, int height, int bytes) { // the shader resource view, the renderer draws with it
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = bytes == 1 ? DXGI_FORMAT_A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM; // drawing_mask.hlsl makes the first one white
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT; // change_texture()
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data = { pixels, (UINT)(width * bytes), 0 };

    ID3D11Texture2D* texture = nullptr;
    if (FAILED(celosia_win32::d3d::device->CreateTexture2D(&desc, &data, &texture))) {
        celosia_win32::d3d::look_for_loss();
        return nullptr;
    }
    ID3D11ShaderResourceView* view = nullptr;
    celosia_win32::d3d::device->CreateShaderResourceView(texture, nullptr, &view);
    texture->Release(); // the view keeps it alive
    return view;
}

bool celosia::platform::change_texture(void* native, const unsigned char* pixels, int image_width, int x, int y, int width, int height) {
    const UINT bytes = celosia_win32::renderer::is_mask((ID3D11ShaderResourceView*)native) ? 1 : 4;
    ID3D11Resource* resource = nullptr;
    ((ID3D11ShaderResourceView*)native)->GetResource(&resource);
    const D3D11_BOX box = { (UINT)x, (UINT)y, 0, (UINT)(x + width), (UINT)(y + height), 1 };
    celosia_win32::d3d::device_context->UpdateSubresource(resource, 0, &box, pixels + ((size_t)y * image_width + x) * bytes, (UINT)image_width * bytes, 0);
    resource->Release();
    return true;
}

void celosia::platform::free_texture(void* native) {
    ((ID3D11ShaderResourceView*)native)->Release();
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, hwnd, client_size, goes_to, state, before_full, normal_rect, window_dpi, visible, in_front, shows_for, blurred, takes_text, takes_text_at);
