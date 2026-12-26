#include "../ui.h"
#include <windows.h>

// keys that work while another program is in front. windows tells a window about them, one that's only there for that. glfw's backend has them
// from here as well

using namespace celosia;

static HWND told = nullptr;
static std::vector<t_id> had; // each one's number is where it is in here

static LRESULT CALLBACK hears(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    if (message != WM_HOTKEY)
        return DefWindowProcW(window, message, w_param, l_param);
    if (w_param < had.size())
        platform::hotkey_pressed(had[w_param]);
    return 0;
}

static void let_go() {
    for (size_t i = 0; i < had.size(); i++)
        UnregisterHotKey(told, (int)i);
    had.clear();
}

static void end() {
    let_go();
    if (told)
        DestroyWindow(told);
    told = nullptr;
}

static bool take(const t_shortcut& keys, int number) {
    bool shift = false;
    const int key = keys.key ? keys.key : platform::key_with(keys.sign, &shift);
    const UINT held = MOD_NOREPEAT | (keys.control ? MOD_CONTROL : 0) | (keys.shift || shift ? MOD_SHIFT : 0) | (keys.alt ? MOD_ALT : 0) | (keys.super ? MOD_WIN : 0);
    return key && RegisterHotKey(told, number, held, (UINT)key);
}

void celosia::platform::take_keys(const std::vector<t_asked_keys>& all, bool picking) {
    let_go();
    if (!told) {
        const wchar_t* const name = L"CelosUI keys";
        WNDCLASSW kind = {};
        kind.lpfnWndProc = hears;
        kind.hInstance = GetModuleHandleW(nullptr);
        kind.lpszClassName = name;
        RegisterClassW(&kind);
        told = CreateWindowExW(0, name, name, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, kind.hInstance, nullptr);
        at_end(end);
    }
    if (!told || picking)
        return;
    for (const t_asked_keys& one : all) {
        const bool works = take(one.keys, (int)had.size());
        had.push_back(one.id);
        hotkey_works(one.id, works);
    }
}
