#include "../win32/ui_win32.h"
#include <optional>

// of the window that's being worked with
static DWORD mouse_tracked = 0;    // TrackMouseEvent()'s flags, it says when the mouse leaves
static int buttons_down = 0;       // a bit per button
static wchar_t high = 0;           // the first half of a character that's typed, see typed()

static void mouse_button(HWND hwnd, int button, bool down) { // the window keeps getting the mouse while a button is held on it, also outside of it
    if (down && buttons_down == 0 && GetCapture() == nullptr)
        SetCapture(hwnd);
    buttons_down = down ? buttons_down | (1 << button) : buttons_down & ~(1 << button);
    if (!down && buttons_down == 0 && GetCapture() == hwnd)
        ReleaseCapture();
    celosia::input::add_mouse_button(button, down);
}

static void mouse_moved(HWND hwnd, POINT pos, DWORD area = 0) { // in the window. area: TME_NONCLIENT over the maximize button
    if (mouse_tracked != (TME_LEAVE | area)) {
        TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE | area, hwnd, 0 };
        mouse_tracked = TrackMouseEvent(&track) ? TME_LEAVE | area : 0;
    }
    celosia::input::add_mouse_pos(t_vec2((float)pos.x, (float)pos.y));
}

std::wstring celosia_win32::wide(std::string_view text) {
    std::wstring out((size_t)MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), (int)out.size());
    return out;
}

std::string celosia_win32::narrow(const wchar_t* text, int length) {
    if (length < 0)
        length = (int)wcslen(text);
    std::string out((size_t)WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), (int)out.size(), nullptr, nullptr);
    return out;
}

static void typed(wchar_t unit) { // utf-16, a character past the first 65536 comes in two
    if (IS_HIGH_SURROGATE(unit)) {
        high = unit;
        return;
    }
    if (IS_LOW_SURROGATE(unit)) {
        if (high)
            celosia::input::add_char(0x10000 + (((unsigned int)high - 0xD800) << 10) + ((unsigned int)unit - 0xDC00));
    }
    else
        celosia::input::add_char(unit);
    high = 0;
}

template<class T> static T of_composition(HIMC context, DWORD which) {
    T out;
    const LONG bytes = ImmGetCompositionStringW(context, which, nullptr, 0);
    if (bytes <= 0)
        return out;
    out.resize((size_t)bytes / sizeof(out[0]));
    ImmGetCompositionStringW(context, which, out.data(), (DWORD)bytes);
    return out;
}

static void composition(HWND hwnd, LPARAM changed) { // an input method (chinese, japanese, korean) typed something, or changed what it's putting together
    const HIMC context = ImmGetContext(hwnd);
    if (!context)
        return;
    if (changed & GCS_RESULTSTR) {
        for (const wchar_t unit : of_composition<std::wstring>(context, GCS_RESULTSTR))
            typed(unit);
        celosia::input::add_composition("", 0);
    }
    if (changed & GCS_COMPSTR) {
        const std::wstring text = of_composition<std::wstring>(context, GCS_COMPSTR);
        const std::string marks = of_composition<std::string>(context, GCS_COMPATTR); // one for each of its units
        const auto in_utf8 = [&](size_t units) { return units > 0 ? (int)celosia_win32::narrow(text.c_str(), (int)smaller(units, text.size())).size() : 0; };
        const char target[] = { ATTR_TARGET_CONVERTED, ATTR_TARGET_NOTCONVERTED };
        const size_t from = smaller(marks.find_first_of(target, 0, 2), marks.size()), to = smaller(marks.find_first_not_of(target, from, 2), marks.size());
        celosia::input::add_composition(celosia_win32::narrow(text.c_str(), (int)text.size()), in_utf8(ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0) & 0xFFFF), in_utf8(from), in_utf8(to));
    }
    else if (changed == 0) // it was canceled
        celosia::input::add_composition("", 0);
    ImmReleaseContext(hwnd, context);
}

static bool is_news(UINT msg) { // it may change what the window shows. windows also asks and tells a lot that doesn't
    switch (msg)
    {
    case WM_NULL: case WM_NCHITTEST: case WM_SETCURSOR: case WM_GETOBJECT: case WM_GETICON: case WM_ERASEBKGND: case WM_NCPAINT: case WM_NCACTIVATE:
    case WM_NCCALCSIZE: case WM_GETMINMAXINFO: case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED: case WM_MOVE:
        return false;
    }
    return true;
}

static const char first = 0; // stands for the app's first window, which has no t_state of its own

celosia::ui::t_state* celosia_win32::window::state_of(HWND hwnd) {
    const LONG_PTR whose = GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    return whose == (LONG_PTR)&first ? nullptr : (celosia::ui::t_state*)whose;
}

static LRESULT WINAPI wnd_proc(HWND hwnd, UINT msg, WPARAM w_param, LPARAM l_param)
{
    using namespace celosia_win32;
    using namespace celosia_win32::window;
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)((const CREATESTRUCTW*)l_param)->lpCreateParams);
    std::optional<celosia::ui::meanwhile> in; // the window's ui is the one that's worked with
    if (GetWindowLongPtrW(hwnd, GWLP_USERDATA)) // before that it is already
        in.emplace(state_of(hwnd));
    if (is_news(msg))
        celosia::windows::happened();

    if (intptr_t result = 0; celosia::platform::on_message && celosia::platform::on_message(msg, w_param, l_param, result))
        return result;
    // to windows the maximize button is one of its own, see WM_NCHITTEST. to the ui the mouse is like anywhere else in the window
    POINT over_button = { GET_X_LPARAM(l_param), GET_Y_LPARAM(l_param) };
    const bool on_button = w_param == HTMAXBUTTON && msg >= WM_NCMOUSEMOVE && msg <= WM_NCMBUTTONDBLCLK && ScreenToClient(hwnd, &over_button);
    if (on_button)
        msg += WM_MOUSEMOVE - WM_NCMOUSEMOVE; // they're in the same order
    switch (msg)
    {
    case WM_MOUSEMOVE:
        mouse_moved(hwnd, on_button ? over_button : POINT{ GET_X_LPARAM(l_param), GET_Y_LPARAM(l_param) }, on_button ? TME_NONCLIENT : 0);
        return 0;
    case WM_MOUSELEAVE: case WM_NCMOUSELEAVE:
        if (mouse_tracked != (msg == WM_MOUSELEAVE ? TME_LEAVE : TME_LEAVE | TME_NONCLIENT)) // it only went from the button to the rest of the window, or back
            return 0;
        mouse_tracked = 0;
        celosia::input::add_mouse_pos(t_vec2(-FLT_MAX, -FLT_MAX));
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: mouse_button(hwnd, celosia::input::left, true); return 0;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: mouse_button(hwnd, celosia::input::right, true); return 0;
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: mouse_button(hwnd, celosia::input::middle, true); return 0;
    case WM_LBUTTONUP: mouse_button(hwnd, celosia::input::left, false); return 0;
    case WM_RBUTTONUP: mouse_button(hwnd, celosia::input::right, false); return 0;
    case WM_MBUTTONUP: mouse_button(hwnd, celosia::input::middle, false); return 0;
    case WM_MOUSEWHEEL:
        celosia::input::add_wheel((float)GET_WHEEL_DELTA_WPARAM(w_param) / (float)WHEEL_DELTA);
        return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP:
        if (w_param < 256) // celosia::keys are the virtual key codes
            celosia::input::add_key((int)w_param, msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
        break; // alt+f4 and the like still work
    case WM_CHAR:
        typed((wchar_t)w_param);
        return 0;
    // the ui shows what an input method is putting together itself, where it's typed, windows only shows the list to pick from
    case WM_IME_SETCONTEXT:
        l_param &= ~(LPARAM)ISC_SHOWUICOMPOSITIONWINDOW;
        break;
    case WM_IME_STARTCOMPOSITION:
        return 0;
    case WM_IME_COMPOSITION:
        composition(hwnd, l_param);
        return 0;
    case WM_IME_ENDCOMPOSITION:
        celosia::input::add_composition("", 0);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l_param) == HTCLIENT) {
            SetCursor(LoadCursor(nullptr, cursor));
            return TRUE;
        }
        break;
    case WM_SETFOCUS:
        to_front(hwnd);
        celosia::input::add_focus(true);
        if (POINT pos; GetCursorPos(&pos) && WindowFromPoint(pos) == hwnd && ScreenToClient(hwnd, &pos)) // losing it forgot where the mouse is, a click may come before it moves
            mouse_moved(hwnd, pos);
        return 0;
    case WM_KILLFOCUS:
        buttons_down = 0; // input lets go of them
        if (GetCapture() == hwnd)
            ReleaseCapture();
        celosia::input::add_focus(false);
        return 0;
    case WM_SIZE:
        resized(w_param == SIZE_MINIMIZED ? t_vec2(0.f, 0.f) : t_vec2((float)LOWORD(l_param), (float)HIWORD(l_param)), w_param == SIZE_MAXIMIZED);
        return 0;
    case WM_SHOWWINDOW: // the one it stays above is minimized, or comes back from that
        if (l_param == SW_PARENTCLOSING || l_param == SW_PARENTOPENING)
            hidden(l_param == SW_PARENTCLOSING);
        break;
    // a window that can be resized has the system's frame, for snapping. none of it is seen
    case WM_NCCALCSIZE: {
        RECT& area = w_param ? ((NCCALCSIZE_PARAMS*)l_param)->rgrc[0] : *(RECT*)l_param;
        area = client_area(hwnd, area);
        return 0;
    }
    case WM_NCHITTEST: {
        POINT pos = { GET_X_LPARAM(l_param), GET_Y_LPARAM(l_param) };
        return layouts && ScreenToClient(hwnd, &pos) && celosia::platform::maximize_button.contains(t_vec2((float)pos.x, (float)pos.y)) ? HTMAXBUTTON : HTCLIENT; // windows 11 shows its layouts then
    }
    case WM_NCPAINT:
        return 0;
    case WM_NCACTIVATE:
        return DefWindowProcW(hwnd, msg, w_param, -1); // -1: without drawing it
    case WM_GETMINMAXINFO:
        if (celosia::platform::resizable) {
            const t_vec2 smallest = celosia::platform::min_size * celosia::style::scale;
            ((MINMAXINFO*)l_param)->ptMinTrackSize = { (LONG)rounded(smallest.x), (LONG)rounded(smallest.y) };
        }
        return 0;
    case WM_DPICHANGED:
        rescaled(LOWORD(w_param), t_vec2((float)((const RECT*)l_param)->left, (float)((const RECT*)l_param)->top));
        return 0;
    case WM_DISPLAYCHANGE:
        refit();
        break;
    case WM_GETOBJECT:
        if ((LONG)l_param == -25) // UiaRootObjectId
            return ui_automation::asked(hwnd, w_param, l_param);
        break;
    case WM_SYSCOLORCHANGE:
        ui_automation::refresh_preferences();
        celosia::ui::redraw();
        break;
    case WM_SETTINGCHANGE:
        ui_automation::refresh_preferences();
        if (w_param == SPI_SETWORKAREA)
            refit();
        break;
    case WM_PAINT: // what was on screen is gone
        celosia::ui::redraw();
        break;
    case WM_SYSCOMMAND:
        if ((w_param & 0xfff0) == SC_KEYMENU) // Disable ALT application menu
            return 0;
        break;
    case WM_DROPFILES:
        if (dropped)
            dropped(hwnd, (HDROP)w_param);
        return 0;
    case WM_CLOSE:
        celosia::platform::ask_to_close();
        return 0;
    case WM_QUERYENDSESSION: // windows wants to shut down. it asks the user what to do about an app that says no
        if (!celosia::platform::stays())
            return TRUE;
        celosia::platform::ask_to_close();
        return FALSE;
    case WM_ENDSESSION:
        if (w_param) // otherwise it doesn't after all
            celosia::platform::close();
        return 0;
    case WM_DESTROY:
        if (goes)
            goes(hwnd);
        celosia::platform::close();
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, w_param, l_param);
}

static std::wstring class_name() { return L"CelosUI " + std::to_wstring((uintptr_t)&wnd_proc); } // a dll in the same process can have celosui in it too

HWND celosia_win32::window::create(LPCWSTR title, t_vec2 pos, t_vec2 size, DWORD extended_style, HWND owner, celosia::ui::t_state* state) {
    const std::wstring name = class_name();
    WNDCLASSEXW wc = {
        sizeof(wc),
        CS_HREDRAW | CS_VREDRAW,
        wnd_proc,
        0L, 0L,
        GetModuleHandle(nullptr),
        nullptr, LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr,
        name.c_str(),
        nullptr
    };
    RegisterClassExW(&wc); // the first window does, for all of them

    return CreateWindowExW(
        extended_style,
        name.c_str(),
        title,
        WS_POPUP | (owner ? 0 : WS_MINIMIZEBOX), // the taskbar can minimize it
        (int)pos.x, (int)pos.y, (int)size.x, (int)size.y,
        owner, nullptr,
        wc.hInstance,
        state ? (void*)state : (void*)&first
    );
}

HWND celosia_win32::window::create_hidden(WNDPROC heard) {
    const std::wstring name = L"CelosUI " + std::to_wstring((uintptr_t)heard);
    WNDCLASSW kind = {};
    kind.lpfnWndProc = heard;
    kind.hInstance = GetModuleHandleW(nullptr);
    kind.lpszClassName = name.c_str();
    RegisterClassW(&kind); // the second time it's there already
    return CreateWindowExW(WS_EX_TOOLWINDOW, name.c_str(), L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, kind.hInstance, nullptr); // no child of HWND_MESSAGE, those don't hear what's for all windows
}

void celosia_win32::window::destroy(HWND hwnd) {
    DestroyWindow(hwnd); // fails harmlessly if the window was already closed
    UnregisterClassW(class_name().c_str(), GetModuleHandle(nullptr)); // and while there are others
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, mouse_tracked, buttons_down, high, celosia_win32::window::cursor);
