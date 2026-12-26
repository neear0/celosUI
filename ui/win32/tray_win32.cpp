#include "../win32/ui_win32.h"
#include <atomic>
#include <future>
#include <mutex>
#include <shellapi.h>
#include <thread>

#pragma comment(lib, "shell32.lib")

// platform::tray() on windows. the taskbar tells a window about the icon, and the menu is windows' own. that one only comes back once
// it's closed, so all of this has a thread of its own and the app goes on

using namespace celosia;
using celosia_win32::wide;

static constexpr UINT on_icon = WM_APP, another_look = WM_APP + 1, ends = WM_APP + 2;

static std::mutex& guard = *new std::mutex; // of the next one
static std::shared_ptr<const platform::t_tray_look>& look = *new std::shared_ptr<const platform::t_tray_look>;
static std::thread& thread = *new std::thread;
static HWND listener = nullptr; // the thread's

static std::shared_ptr<const platform::t_tray_look> newest() {
    const std::lock_guard lock(guard);
    return look;
}

// all of these are for the thread
static UINT taskbar_is_there = 0; // the taskbar says so to all windows
static HICON icon = nullptr;
static bool shows = false;

static NOTIFYICONDATAW about(HWND hwnd) {
    NOTIFYICONDATAW out = {};
    out.cbSize = sizeof(out);
    out.hWnd = hwnd;
    out.uID = 1;
    return out;
}

static void put(HWND hwnd) {
    const std::shared_ptr<const platform::t_tray_look> now = newest();
    if (!now)
        return;
    NOTIFYICONDATAW data = about(hwnd);
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = on_icon;
    wide(now->tip).copy(data.szTip, std::size(data.szTip) - 1);
    const int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(hwnd));
    const HICON before = icon;
    icon = now->icon.rgba.empty() ? celosia_win32::own_icon(size) : celosia_win32::as_icon(now->icon, size);
    data.hIcon = icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
    const bool is_new = !shows;
    shows = Shell_NotifyIconW(is_new ? NIM_ADD : NIM_MODIFY, &data);
    if (before)
        DestroyIcon(before);
    if (shows && is_new) {
        data.uVersion = NOTIFYICON_VERSION_4; // says where the mouse is
        Shell_NotifyIconW(NIM_SETVERSION, &data);
    }
    if (!shows)
        SetTimer(hwnd, 1, 2000, nullptr); // the taskbar can be busy right after the user signed in
    platform::tray_there(shows);
}

static HMENU as_menu(const std::vector<menu::t_entry>& entries, size_t& at, int level) {
    const HMENU out = CreatePopupMenu();
    while (at < entries.size() && entries[at].level == level) {
        const menu::t_entry& entry = entries[at++]; // so 0 is none
        if (entry.line) {
            AppendMenuW(out, MF_SEPARATOR, 0, nullptr);
            continue;
        }
        std::wstring label;
        for (const wchar_t c : wide(entry.label)) // one of them is in front of the letter that's the key for it
            label.append(c == L'&' ? 2 : 1, c);
        if (!entry.shortcut.empty())
            label += L'\t' + wide(entry.shortcut);
        const UINT state = MF_STRING | (entry.checked ? MF_CHECKED : 0) | (entry.enabled ? 0 : MF_GRAYED);
        if (entry.opens)
            AppendMenuW(out, state | MF_POPUP, (UINT_PTR)as_menu(entries, at, level + 1), label.c_str());
        else
            AppendMenuW(out, state, at, label.c_str());
    }
    return out;
}

static void show_menu(HWND hwnd, int x, int y) {
    const std::shared_ptr<const platform::t_tray_look> now = newest();
    if (!now || now->entries.empty())
        return;
    size_t at = 0;
    const HMENU menu = as_menu(now->entries, at, 0);
    SetForegroundWindow(hwnd); // or a click somewhere else doesn't close it
    const UINT how = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | (GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN) | (now->from_the_right ? TPM_LAYOUTRTL : 0);
    const int picked = TrackPopupMenuEx(menu, how, x, y, hwnd, nullptr);
    DestroyMenu(menu);
    if (IsWindow(hwnd))
        PostMessageW(hwnd, WM_NULL, 0, 0); // or the next one closes right away
    if (picked > 0)
        platform::tray_picked(now->entries[(size_t)picked - 1].id);
}

static LRESULT CALLBACK heard(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param) {
    if (message == taskbar_is_there && taskbar_is_there) { // it started again, and knows of none
        shows = false;
        put(hwnd);
        return 0;
    }
    switch (message) {
    case on_icon:
        if (LOWORD(l_param) == NIN_SELECT || LOWORD(l_param) == NIN_KEYSELECT)
            platform::tray_clicked();
        else if (LOWORD(l_param) == WM_CONTEXTMENU)
            show_menu(hwnd, GET_X_LPARAM(w_param), GET_Y_LPARAM(w_param));
        return 0;
    case WM_TIMER:
        KillTimer(hwnd, w_param);
        put(hwnd);
        return 0;
    case another_look:
        put(hwnd);
        return 0;
    case ends:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (NOTIFYICONDATAW data = about(hwnd); std::exchange(shows, false))
            Shell_NotifyIconW(NIM_DELETE, &data);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, w_param, l_param);
}

static void run(std::promise<HWND> made) {
    taskbar_is_there = RegisterWindowMessageW(L"TaskbarCreated");
    const HWND hwnd = celosia_win32::window::create_hidden(heard);
    ChangeWindowMessageFilterEx(hwnd, taskbar_is_there, MSGFLT_ALLOW, nullptr); // also when the app runs as an administrator
    made.set_value(hwnd);
    put(hwnd);
    MSG msg;
    while (hwnd && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (icon)
        DestroyIcon(std::exchange(icon, nullptr));
}

static void end() {
    if (!thread.joinable())
        return;
    PostMessageW(listener, ends, 0, 0);
    thread.join();
    listener = nullptr;
    const std::lock_guard lock(guard);
    look = nullptr;
    platform::tray_there(false);
}

void celosia::platform::show_tray(const std::shared_ptr<const t_tray_look>& now) {
    if (!now)
        return end();
    {
        const std::lock_guard lock(guard);
        look = now;
    }
    if (thread.joinable()) {
        PostMessageW(listener, another_look, 0, 0);
        return;
    }
    at_end(end);
    std::promise<HWND> made;
    std::future<HWND> its = made.get_future();
    thread = std::thread(run, std::move(made));
    listener = its.get();
}
