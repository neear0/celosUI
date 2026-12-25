#include "../ui/ui.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <utility>
#ifdef _WIN32
#include <Windows.h>
#include <UIAutomation.h>
#include <dwmapi.h>
#include <wrl/client.h>
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/sync.h>
#include "input_method.h"
#include "screen_reader.h"
#endif

// checks a real window: its size, maximized and full screen, and moving and resizing it with the real mouse. it takes the
// mouse for a few seconds, so it's only built with CELOSUI_WINDOW_TESTS. on linux it needs xdotool and a window manager, try
// openbox and another one: most move the window themselves (see platform::drag()), in openbox celosui does

using namespace celosia;

static int broken = 0;

static void report(bool ok, const std::string& what) {
    const t_rect rect = platform::window_rect();
    printf("%-8s %s (%.0f,%.0f %.0fx%.0f)\n", ok ? "ok" : "BROKEN", what.c_str(), rect.Min.x, rect.Min.y, rect.GetWidth(), rect.GetHeight());
    fflush(stdout);
    broken += !ok;
}

static void draw() {
    window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
    render::background();
    render::titlebar();
    window::end();
}

static void draw_square() { // on the window's see-through background
    window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
    core::drawlist()->AddRectFilled(t_vec2(100.f, 100.f), t_vec2(200.f, 200.f), IM_COL32(0, 255, 0, 255));
    window::end();
}

static int moved = 0;
static void draw_moving() { // in front of glass and behind it, nothing's see-through
    window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
    t_drawlist* const list = core::drawlist();
    list->AddRectFilled(t_vec2(0.f, 0.f), ui::size, IM_COL32(40, 60, 80, 255));
    const t_vec2 at((float)(moved * 53 % 400), (float)(moved * 31 % 300));
    list->AddRectFilled(at, at + t_vec2(40.f, 40.f), IM_COL32(255, 200, 0, 255));
    effects::blur(list, t_vec2(120.f, 80.f), t_vec2(360.f, 260.f), t_color(1.f, 1.f, 1.f, 0.1f), 8.f, 14.f);
    list->AddRectFilled(ui::size - at - t_vec2(60.f, 30.f), ui::size - at - t_vec2(30.f, 10.f), IM_COL32(255, 255, 255, 255));
    window::end();
}

static void (*shown)() = draw;

static bool run(const std::function<bool()>& until, float seconds = 3.f, void (*window)() = shown) { // frames until it's true, false when it never is
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count() < seconds) {
        if (!platform::poll())
            return false;
        ui::render(window);
        if (until())
            return true;
    }
    return false;
}

#ifdef _WIN32
static const bool see_through = true; // the desktop can show windows that are
static const bool ours = true;   // the window is moved by celosui, and snapped
static const bool waits = false; // the desktop does, for a frame that fits before it shows a window's new size
static bool shows() { return IsWindowVisible((HWND)platform::native_window()); }
static t_rgba on_screen(t_vec2 pos) {
    const HDC screen = GetDC(nullptr);
    const COLORREF color = GetPixel(screen, (int)pos.x, (int)pos.y);
    ReleaseDC(nullptr, screen);
    return color;
}
static std::vector<t_rgba> on_screen(const t_rect& rect) { // 0xRRGGBB, a row after the other
    const int width = (int)rect.GetWidth(), height = (int)rect.GetHeight();
    std::vector<t_rgba> pixels((size_t)width * height);
    BITMAPINFO info = { { sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB } };
    const HDC screen = GetDC(nullptr), copy = CreateCompatibleDC(screen);
    const HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    const HGDIOBJ before = SelectObject(copy, bitmap);
    BitBlt(copy, 0, 0, width, height, screen, (int)rect.Min.x, (int)rect.Min.y, SRCCOPY);
    SelectObject(copy, before);
    GetDIBits(copy, bitmap, 0, height, pixels.data(), &info, DIB_RGB_COLORS);
    for (t_rgba& pixel : pixels)
        pixel &= 0xFFFFFF; // the desktop leaves something in the rest
    DeleteObject(bitmap);
    DeleteDC(copy);
    ReleaseDC(nullptr, screen);
    return pixels;
}
#else
static Display* const display = XOpenDisplay(nullptr);
static const bool see_through = display && XGetSelectionOwner(display, XInternAtom(display, "_NET_WM_CM_S0", False)) != None;
template<class T> static std::vector<T> property(Window window, const char* name) { // T: long, or char for a text
    Atom type;
    int format;
    unsigned long count = 0, left;
    unsigned char* data = nullptr;
    XGetWindowProperty(display, window, XInternAtom(display, name, False), 0, 1024, False, AnyPropertyType, &type, &format, &count, &left, &data);
    const std::vector<T> out((T*)data, (T*)data + count);
    if (data)
        XFree(data);
    return out;
}
static const std::string manager = [] {
    const std::vector<long> window = display ? property<long>(DefaultRootWindow(display), "_NET_SUPPORTING_WM_CHECK") : std::vector<long>();
    const std::vector<char> name = window.empty() ? std::vector<char>() : property<char>((Window)window[0], "_NET_WM_NAME");
    return std::string(name.begin(), name.end());
}();
static const bool ours = manager.empty() || manager == "Openbox"; // the window is moved by celosui, and snapped
static const bool waits = manager.starts_with("Mutter") || manager == "GNOME Shell" || manager == "KWin"; // for a frame that fits before it shows a window's new size
static bool shows() {
    XWindowAttributes window;
    return XGetWindowAttributes(display, (Window)platform::native_window(), &window) && window.map_state == IsViewable;
}
static t_rgba on_screen(t_vec2 pos) { // red first, like windows has it
    XImage* image = XGetImage(display, DefaultRootWindow(display), (int)pos.x, (int)pos.y, 1, 1, AllPlanes, ZPixmap);
    const unsigned long pixel = XGetPixel(image, 0, 0);
    XDestroyImage(image);
    return IM_COL32(pixel >> 16 & 0xFF, pixel >> 8 & 0xFF, pixel & 0xFF, 0);
}
static std::vector<t_rgba> on_screen(const t_rect& rect) { // 0xRRGGBB, a row after the other
    XImage* image = XGetImage(display, DefaultRootWindow(display), (int)rect.Min.x, (int)rect.Min.y, (unsigned int)rect.GetWidth(), (unsigned int)rect.GetHeight(), AllPlanes, ZPixmap);
    std::vector<t_rgba> pixels;
    for (int y = 0; y < image->height; y++)
        for (int x = 0; x < image->width; x++)
            pixels.push_back((t_rgba)XGetPixel(image, x, y) & 0xFFFFFF);
    XDestroyImage(image);
    return pixels;
}
#endif

// a screen reader reads and uses the window from another thread, while the windows go on
static std::atomic<int> pushed = 0;
static std::string note = "two words";
static void draw_form() {
    static bool wifi = false;
    static float volume = 20.f;
    window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
    render::groupbox::area(t_rect(t_vec2(0.f, 0.f), ui::size));
    render::groupbox::begin("Form");
    pushed += widgets::button("Push");
    widgets::toggle("Wifi", &wifi);
    widgets::slider_float("Volume", &volume, 0.f, 100.f);
    widgets::text_box("Note", &note);
    render::groupbox::end();
    window::end();
}

static std::vector<std::pair<bool, std::string>> expected; // by that thread
static void expect(bool ok, const std::string& what) { expected.push_back({ ok, what }); }
template<class F> static bool wait(const F& until) { // there
    for (int i = 0; i < 100; i++) {
        if (until())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    return false;
}
template<class F> static void meanwhile(const F& reads) {
    std::atomic<bool> done = false;
    std::thread thread([&] {
        reads();
        done = true;
    });
    run([&] { return done.load(); }, 60.f);
    report(done, "the window answers a screen reader");
    if (!done) // it would never end
        std::_Exit(1);
    thread.join();
    for (const auto& [ok, what] : std::exchange(expected, {}))
        report(ok, what);
}

#ifdef _WIN32
static HWND red_window(int x, int y, int width, int height) { // behind ours
    WNDCLASSW red = {};
    red.lpfnWndProc = DefWindowProcW;
    red.hInstance = GetModuleHandle(nullptr);
    red.hbrBackground = CreateSolidBrush(RGB(255, 0, 0));
    red.lpszClassName = L"red";
    static const ATOM registered = RegisterClassW(&red);
    (void)registered;
    const HWND behind = CreateWindowExW(WS_EX_TOPMOST, red.lpszClassName, L"", WS_POPUP, x, y, width, height, nullptr, nullptr, red.hInstance, nullptr);
    SetWindowPos(behind, (HWND)platform::native_window(), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    return behind;
}

static bool shows_square_over_red() { // on the screen, the background tints what's behind the window
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::seconds(3) && platform::poll()) {
        ui::render(draw_square);
        const t_vec2 corner = platform::window_rect().Min;
        const COLORREF outside = on_screen(corner + t_vec2(300.f, 300.f));
        if (on_screen(corner + t_vec2(150.f, 150.f)) == RGB(0, 255, 0) && GetRValue(outside) >= GetGValue(outside) + 50 && GetRValue(outside) >= GetBValue(outside) + 50)
            return true;
    }
    const t_vec2 corner = platform::window_rect().Min;
    printf("         on the screen: %06x in the square, %06x next to it\n", on_screen(corner + t_vec2(150.f, 150.f)), on_screen(corner + t_vec2(300.f, 300.f)));
    return false;
}

using Microsoft::WRL::ComPtr;

struct t_reader { // of one window
    const HWND hwnd = (HWND)platform::native_window();
    const std::shared_ptr<accessibility::t_description> description = accessibility::description();
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> window;

    ComPtr<IUIAutomationElement> find(const wchar_t* name) {
        ComPtr<IUIAutomationElement> found;
        VARIANT value;
        value.vt = VT_BSTR;
        value.bstrVal = SysAllocString(name);
        ComPtr<IUIAutomationCondition> condition;
        automation->CreatePropertyCondition(UIA_NamePropertyId, value, &condition);
        wait([&] { return SUCCEEDED(window->FindFirst(TreeScope_Descendants, condition.Get(), &found)) && found; });
        VariantClear(&value);
        return found;
    }
};

static void read(t_reader& reader, void (*reads)(t_reader&)) {
    meanwhile([&] {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
            return expect(false, "ui automation is there");
        if (SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&reader.automation))) && SUCCEEDED(reader.automation->ElementFromHandle(reader.hwnd, &reader.window)))
            reads(reader);
        else
            expect(false, "ui automation finds the window");
        reader.window.Reset();
        reader.automation.Reset();
        CoUninitialize();
    });
}

static void read_form(t_reader& reader) {
    const auto find = [&](const wchar_t* name) { return reader.find(name); };
    const ComPtr<IUIAutomation>& automation = reader.automation;
    const auto type = [](const ComPtr<IUIAutomationElement>& element) {
        CONTROLTYPEID out = 0;
        element->get_CurrentControlType(&out);
        return out;
    };
    const ComPtr<IUIAutomationElement> push = find(L"Push"), wifi = find(L"Wifi"), volume = find(L"Volume"), text = find(L"Note");
    expect(push && wifi && volume && text, "a screen reader finds the widgets by their names");
    if (!push || !wifi || !volume || !text)
        return;
    expect(type(push) == UIA_ButtonControlTypeId && type(volume) == UIA_SliderControlTypeId && type(text) == UIA_EditControlTypeId, "and what they are");

    RECT rect = {};
    push->get_CurrentBoundingRectangle(&rect);
    ComPtr<IUIAutomationElement> under;
    BOOL same = FALSE;
    if (SUCCEEDED(automation->ElementFromPoint({ (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2 }, &under)) && under)
        automation->CompareElements(push.Get(), under.Get(), &same);
    expect(same != FALSE, "the button is where it says");

    ComPtr<IUIAutomationInvokePattern> invoke;
    push->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke));
    expect(invoke && SUCCEEDED(invoke->Invoke()) && wait([] { return pushed == 1; }), "it can be pressed");

    ComPtr<IUIAutomationTogglePattern> toggle;
    wifi->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&toggle));
    ToggleState state = ToggleState_On;
    expect(toggle && SUCCEEDED(toggle->get_CurrentToggleState(&state)) && state == ToggleState_Off && SUCCEEDED(toggle->Toggle())
        && wait([&] { return SUCCEEDED(toggle->get_CurrentToggleState(&state)) && state == ToggleState_On; }), "a toggle says whether it's on, and is switched");

    ComPtr<IUIAutomationRangeValuePattern> range;
    volume->GetCurrentPatternAs(UIA_RangeValuePatternId, IID_PPV_ARGS(&range));
    double amount = 0.0;
    expect(range && SUCCEEDED(range->get_CurrentValue(&amount)) && amount == 20.0 && SUCCEEDED(range->SetValue(60.0))
        && wait([&] { return SUCCEEDED(range->get_CurrentValue(&amount)) && amount == 60.0; }), "a slider is read and set");

    ComPtr<IUIAutomationTextPattern> document;
    ComPtr<IUIAutomationTextRange> words;
    text->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&document));
    const auto read = [&] {
        BSTR out = nullptr;
        words->GetText(-1, &out);
        const std::wstring said(out ? out : L"");
        SysFreeString(out);
        return said;
    };
    int moved = 0;
    const bool has_text = document && SUCCEEDED(document->get_DocumentRange(&words)) && words;
    const bool all = has_text && read() == L"two words";
    const bool first = has_text && SUCCEEDED(words->ExpandToEnclosingUnit(TextUnit_Word)) && read() == L"two ";
    const bool second = has_text && SUCCEEDED(words->Move(TextUnit_Word, 1, &moved)) && moved == 1 && read() == L"words";
    const bool letter = has_text && SUCCEEDED(words->ExpandToEnclosingUnit(TextUnit_Character)) && read() == L"w";
    expect(all && first && second && letter, "a text box is read by words and letters");
    ComPtr<IUIAutomationValuePattern> value;
    text->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value));
    const BSTR given = SysAllocString(L"three");
    const auto says = [&](const wchar_t* what) {
        BSTR out = nullptr;
        const bool same_text = SUCCEEDED(value->get_CurrentValue(&out)) && out && std::wstring_view(out) == what;
        SysFreeString(out);
        return same_text;
    };
    expect(value && SUCCEEDED(value->SetValue(given)) && wait([&] { return says(L"three"); }), "and written to");
    SysFreeString(given);

    const auto focused = [&] {
        const std::lock_guard lock(accessibility::tree_mutex);
        const accessibility::t_node* node = reader.description->tree().focused();
        return node && node->name == "Note";
    };
    expect(SUCCEEDED(text->SetFocus()) && wait(focused), "the keyboard can be sent to it");
}
#endif

static void settle() { run([] { return false; }, 0.3f); }

static bool close_to(t_vec2 a, t_vec2 b) { return fabsf(a.x - b.x) <= 1.f && fabsf(a.y - b.y) <= 1.f; }
static bool close_to(t_rect a, t_rect b) { return close_to(a.Min, b.Min) && close_to(a.Max, b.Max); }
static bool is(platform::e_window_state state) { return platform::window_state() == state && close_to(platform::window_rect().GetSize(), ui::size) && close_to(ui::size, ui::display_size); }

static void move_mouse(t_vec2 pos) { // on the screen
#ifdef _WIN32
    SetCursorPos((int)pos.x, (int)pos.y);
    mouse_event(MOUSEEVENTF_MOVE, 0, 0, 0, 0);
#else
    if (std::system(("xdotool mousemove " + std::to_string((int)pos.x) + " " + std::to_string((int)pos.y)).c_str()))
        printf("xdotool didn't work\n");
#endif
}

static void mouse_to(t_vec2 pos) {
    move_mouse(pos);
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

static void flick() { // pressed, moved and let go of before anyone can look
#ifdef _WIN32
    POINT pos;
    GetCursorPos(&pos);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    SetCursorPos(pos.x + 3, pos.y + 3);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
#else
    if (std::system("xdotool mousedown 1 mousemove_relative 3 3 mouseup 1"))
        printf("xdotool didn't work\n");
#endif
    settle();
}

static void click(t_vec2 pos) {
    mouse_to(pos);
    mouse_button(true);
    mouse_button(false);
}

static void hold(t_vec2 from, t_vec2 by) {
    mouse_to(from);
    mouse_button(true);
    for (int i = 1; i <= 4; i++)
        mouse_to(from + by * (i / 4.f));
}

static void pull(t_vec2 from, t_vec2 by) {
    hold(from, by);
    mouse_button(false);
    settle();
}

static void draw_bordered() {
    window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
    core::drawlist()->AddRectFilled(t_vec2(0.f, 0.f), ui::size, IM_COL32(255, 0, 0, 255));
    core::drawlist()->AddRectFilled(t_vec2(6.f, 6.f), ui::size - t_vec2(6.f, 6.f), IM_COL32(0, 255, 0, 255));
    window::end();
}

static void report_fits(const t_rect& rect, bool left) { // pulls an edge back and forth and looks at the screen meanwhile. a frame of another size than its window's is missing a border, or has the edge that nobody pulls in another place
    const t_rgba red = 0xFF0000, green = 0x00FF00;
    const t_rect row(rect.Min.x - 140.f, rect.GetCenter().y, rect.Max.x + 240.f, rect.GetCenter().y + 1.f);
    const t_vec2 from(left ? rect.Min.x + 2.f : rect.Max.x - 2.f, row.Min.y);
    const int still = (int)((left ? rect.Max.x - 1.f : rect.Min.x) - row.Min.x);
    int looks = 0, fit = 0, furthest = 0;
    shown = draw_bordered;
    mouse_to(from);
    mouse_button(true);
    std::atomic<bool> done = false;
    std::thread hand([&] {
        for (int i = 0; i < 250; i++) {
            move_mouse(from + t_vec2(sinf((float)i * 0.035f) * (left ? -90.f : 160.f), 0.f));
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        done = true;
    });
    std::thread eye([&] {
        for (; !done; std::this_thread::sleep_for(std::chrono::milliseconds(1))) {
            const std::vector<t_rgba> pixels = on_screen(row);
            const auto seen = [&](int i) { return pixels[i] == red || pixels[i] == green; };
            int first = 0, last = (int)pixels.size() - 1;
            while (first < last && !seen(first))
                first++;
            while (last > first && !seen(last))
                last--;
            const int off = abs((left ? last : first) - still);
            bool fits = off == 0;
            for (int i = first; fits && i <= last; i++)
                fits = pixels[i] == (i < first + 6 || i > last - 6 ? red : green);
            looks++;
            fit += fits;
            furthest = ImMax(furthest, off);
        }
    });
    run([&] { return done.load(); }, 20.f);
    hand.join();
    eye.join();
    mouse_button(false);
    shown = draw;
    settle();
    char text[160];
    snprintf(text, sizeof(text), "pulled by its %s edge %d%% of %d looks at the screen show a frame that fits, the other edge moves by %d pixels at most", left ? "left" : "right", fit * 100 / ImMax(looks, 1), looks, furthest);
    report(!waits || fit * 100 >= looks * 90, text);
}

#ifndef _WIN32
static t_screen_reader* reader = nullptr;
#endif

// another window of the app, both show and switch the same thing
static const char* const other_name = "Another window";
static const t_rect first_square(30.f, 100.f, 80.f, 150.f), other_square(100.f, 80.f, 200.f, 160.f); // in their windows
static std::atomic<bool> switched = false;
static bool other_moves = false;
static int first_frames = 0, other_frames = 0;

static void square(const t_rect& rect) {
    const t_id id = core::id("Square");
    core::add(rect, id);
    accessibility::item(accessibility::e_role::toggle, "Square", { .state = switched ? accessibility::state_on : 0u });
    if (core::button(rect, id))
        switched = !switched;
    core::drawlist()->AddRectFilled(rect.Min, rect.Max, switched ? IM_COL32(0, 255, 0, 255) : IM_COL32(0, 0, 255, 255));
}

static void draw_other() {
    other_frames++;
    window::begin("another", t_vec2(0.f, 0.f), ui::size);
    if (switched)
        variables::title = { "It's ", "on" };
    render::titlebar();
    square(other_square);
    if (other_moves)
        core::drawlist()->AddRectFilled(t_vec2(0.f, 60.f), t_vec2((float)(other_frames % 50), 70.f), IM_COL32_WHITE);
    window::end();
}

static void draw_first() {
    first_frames++;
    window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
    render::titlebar();
    square(first_square);
    window::end();
}

static t_rect rect_of(const char* name) {
    const ui::meanwhile in(windows::state(name));
    return platform::window_rect();
}
static t_rect other_rect() { return rect_of(other_name); }

static std::string other_title() { // as the system knows it
    const ui::meanwhile in(windows::state(other_name));
#ifdef _WIN32
    char title[64] = "";
    GetWindowTextA((HWND)platform::native_window(), title, sizeof(title));
    return title;
#else
    char* title = nullptr;
    XFetchName(display, (Window)platform::native_window(), &title);
    const std::string out = title ? title : "";
    XFree(title);
    return out;
#endif
}

static void several_windows(const t_rect& rect) { // the first one is there
    const auto shows = [](bool on) { // both of them, on the screen
        const t_rgba color = on ? IM_COL32(0, 255, 0, 0) : IM_COL32(0, 0, 255, 0);
        return on_screen(platform::window_rect().Min + first_square.GetCenter()) == color && on_screen(other_rect().Min + other_square.GetCenter()) == color;
    };
    const auto report_both = [&](bool ok, const char* what) {
        report(ok, what);
        if (!ok && windows::is_open(other_name))
            printf("         the other one is at %.0f,%.0f, on the screen: %06x and %06x\n", other_rect().Min.x, other_rect().Min.y, on_screen(platform::window_rect().Min + first_square.GetCenter()), on_screen(other_rect().Min + other_square.GetCenter()));
    };
    shown = draw_first;
    platform::set_window_rect(rect);
    settle();
    const auto open = [] { windows::open(other_name, t_vec2(320.f, 200.f), draw_other); };
    open();
    report_both(run([&] { return windows::state(other_name) && close_to(other_rect().GetSize(), t_vec2(320.f, 200.f) * style::scale) && shows(false); }), "another window opens over the first");
    report_both(close_to(other_rect().GetCenter(), rect.GetCenter()) && other_title() == other_name, "in the middle of it, with its title");

    click(other_rect().Min + other_square.GetCenter());
    report_both(run([&] { return shows(true); }) && other_title() == "It's on", "a click in it shows in both, and a title it changes in the taskbar");
    click(rect.Min + first_square.GetCenter());
    settle();
    report_both(shows(false), "and so does one in the first, which stays under it");

    const t_rect before = other_rect();
    pull(before.Min + t_vec2(150.f, 20.f), t_vec2(60.f, -70.f));
    report_both(close_to(other_rect(), t_rect(before.Min + t_vec2(60.f, -70.f), before.Max + t_vec2(60.f, -70.f))) && close_to(platform::window_rect(), rect), "the mouse moves it, the first stays");

    mouse_to(t_vec2(rect.Min.x + 5.f, rect.Max.y + 60.f)); // over neither
    settle();
    other_moves = true;
    first_frames = other_frames = 0;
    run([] { return false; }, 1.f);
    other_moves = false;
    char text[128];
    snprintf(text, sizeof(text), "while it moves the first one rests: %d frames in a second, and %d in it", first_frames, other_frames);
    report_both(first_frames <= 15 && other_frames >= first_frames * 2, text);

    const int restored = platform::devices_restored;
    switched = true;
    ui::wake();
    platform::lose_device("a check");
    report_both(run([&] { return platform::devices_restored == restored + 1 && shows(true); }), "both are there again after the graphics device was lost");

    const float interval = std::exchange(ui::idle_interval, 5.f); // for as long none of them looks by itself
    std::thread somewhere_else([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        switched = false;
        ui::wake();
    });
    report_both(run([&] { return shows(false); }, 2.f), "ui::wake() lets both show what another thread changed");
    somewhere_else.join();
    ui::idle_interval = interval;

    const t_rect moved = other_rect();
    windows::open("Second", t_vec2(320.f, 200.f), [] {});
    windows::open("Third", t_vec2(320.f, 200.f), [] {});
    run([] { return windows::state("Second") && windows::state("Third"); });
    const float down = IM_TRUNC(style::titlebar::height);
    report(close_to(rect_of("Second"), before) && close_to(rect_of("Third").Min, before.Min + t_vec2(down, down)), "one that would open right over another goes a little further down");
    windows::close("Second");
    windows::close("Third");
    settle();

    const float size = IM_TRUNC(style::titlebar::button_size), gap = IM_TRUNC((style::titlebar::height - size) * 0.5f);
    click(t_vec2(moved.Max.x - gap - size * 0.5f, moved.Min.y + gap + size * 0.5f));
    report(run([] { return !windows::is_open(other_name); }), "its button closes it, the first goes on");
    open();
    report_both(run([&] { return windows::state(other_name) && shows(false); }) && close_to(other_rect(), moved), "opened again it's where it was");
#ifdef _WIN32
    {
        const auto reader = [] {
            const ui::meanwhile in(windows::state(other_name));
            return std::make_unique<t_reader>();
        }();
        read(*reader, [](t_reader& reader) {
            const ComPtr<IUIAutomationElement> square = reader.find(L"Square");
            ComPtr<IUIAutomationTogglePattern> toggle;
            if (square)
                square->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&toggle));
            expect(toggle && SUCCEEDED(toggle->Toggle()) && wait([] { return switched.load(); }), "a screen reader finds what's in the other window and uses it");
        });
        switched = false;
        ui::wake();
    }
    const auto size_of_other = [] {
        const ui::meanwhile in(windows::state(other_name));
        return ui::display_size.x;
    };
    platform::minimize();
    report_both(run([&] { return size_of_other() == 0.f; }), "minimizing the first takes it along");
    platform::restore();
    report_both(run([&] { return size_of_other() > 0.f && shows(false); }), "and it comes back with it");
#else
    reader->turn(true);
    run([] { return reader->knows_app(); });
    meanwhile([] {
        const std::vector<std::string> windows = reader->children(t_screen_reader::root);
        const std::string square = windows.size() == 2 ? reader->find("Square", windows[1]) : "";
        expect(!square.empty() && reader->press(square) && wait([] { return switched.load(); }), "a screen reader finds what's in the other window and uses it");
        expect(wait([&] { return reader->is(reader->find("Square", windows[0]), t_screen_reader::pressed); }), "and sees it in the first one");
    });
    reader->stop();
    report(run([] { return !accessibility::active; }), "when the bus is gone it goes on without");
    switched = false;
    ui::wake();
#endif
    settle();
    shown = draw;
}

static std::string texts[3]; // in the first window, in the other one and a password
static bool submitted = false;

static void draw_texts(const char* window, const char* label, std::string* text, bool password) {
    window::begin(window, t_vec2(0.f, 0.f), ui::size);
    render::titlebar();
    render::groupbox::begin("Texts");
    submitted |= widgets::text_box(label, text).submitted;
    if (password)
        widgets::text_box("Password", &texts[2], { .password = true });
    render::groupbox::end();
    window::end();
}

static t_rect box_of(const char* label) { // in the window that's worked with, on the screen
    const std::shared_ptr<accessibility::t_description> description = accessibility::description();
    const std::lock_guard lock(accessibility::tree_mutex);
    for (const accessibility::t_node& node : description->tree().nodes)
        if (node.name == label)
            return t_rect(node.rect.Min + platform::window_rect().Min, node.rect.Max + platform::window_rect().Min);
    return {};
}

static void links(const t_rect& rect) { // in a text, they open in the browser
    accessibility::listen(true);
    shown = [] {
        window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
        render::titlebar();
        render::groupbox::begin("Links");
        widgets::markdown("Text", "This is [a link](https://example.com/?a='1'&b=2).");
        render::groupbox::end();
        window::end();
    };
    platform::set_window_rect(rect);
    settle();
    const t_vec2 link = box_of("a link").GetCenter();
    mouse_to(link);
    report(ui::cursor == ui::cursor_hand, "the mouse is a hand over a link");
#ifndef _WIN32
    char folder[] = "/tmp/celosui_XXXXXX"; // with something in it that says it's the browser
    const std::string in = mkdtemp(folder), path = getenv("PATH");
    std::ofstream(in + "/xdg-open") << "#!/bin/sh\necho \"$@\" > " << in << "/opened\n";
    std::filesystem::permissions(in + "/xdg-open", std::filesystem::perms::owner_all);
    setenv("PATH", (in + ":" + path).c_str(), 1);
    click(link);
    report(run([&] {
        std::string opened;
        std::getline(std::ifstream(in + "/opened"), opened);
        return opened == "https://example.com/?a=%271%27&b=2";
    }), "which opens in the browser");
    setenv("PATH", path.c_str(), 1);
    std::filesystem::remove_all(in);
#endif
    for (int i = 0; i < ui::cursor_count; i++)
        platform::set_cursor((ui::e_cursor)i);
    accessibility::listen(false);
}

#ifdef _WIN32
static void typing(const t_rect& rect) {
    accessibility::listen(true);
    shown = [] { draw_texts("window checks", "Text", &texts[0], true); };
    platform::set_window_rect(rect);
    settle();
    click(box_of("Text").GetCenter());
    for (const BYTE key : { (BYTE)'A', (BYTE)'B', (BYTE)VK_TAB, (BYTE)'C', (BYTE)'D' }) { // all at once, like a password manager
        keybd_event(key, 0, 0, 0);
        keybd_event(key, 0, KEYEVENTF_KEYUP, 0);
    }
    report(run([] { return texts[0] == "ab" && texts[2] == "cd"; }), "what's typed after tab goes to the next text box, however fast that comes");
    accessibility::listen(false);
}
#else
static t_input_method* method = nullptr;

static void key(const char* name) {
    if (std::system((std::string("xdotool key ") + name).c_str()))
        printf("xdotool didn't work\n");
}

static void input_methods(const t_rect& rect) { // like the ones for chinese, japanese and korean, see input_method.h
    accessibility::listen(true);
    shown = [] { draw_texts("window checks", "Text", &texts[0], true); };
    platform::set_window_rect(rect);
    settle();
    const auto composes = [](const char* letters, const char* text, int which = 0) { // and what was typed before
        return run([=] { return input::composition() == letters && texts[which] == text; });
    };
    const t_rect box = box_of("Text"), password = box_of("Password");
    click(box.GetCenter());
    key("a b");
    int from, to;
    bool ok = composes("ab", "");
    input::composition_marked(&from, &to);
    report(ok && input::composition_cursor() == 2 && from == 1 && to == 2, "what an input method puts together shows where it's typed");
    int at[4];
    {
        const std::lock_guard lock(method->mutex);
        std::copy(std::begin(method->at), std::end(method->at), at);
    }
    report(box.Contains(t_vec2((float)at[0], (float)at[1])) && box.Contains(t_vec2((float)(at[0] + at[2]), (float)(at[1] + at[3]))), "it knows where on the screen that is");
    key("BackSpace");
    report(composes("a", ""), "a key it uses does nothing else");
    key("space c Return");
    report(composes("", "AC") && run([] { return submitted; }), "it types what's done, then enter arrives");

    key("d");
    composes("d", "AC");
    click(t_vec2(box.Min.x + 12.f, box.GetCenter().y));
    report(composes("", "ACd"), "a click in the text finishes a word, once");
    key("Home e");
    composes("e", "ACd");
    const int asked = method->keys;
    key("--delay 0 Tab p q"); // all at once, like a password manager
    report(run([] { return texts[0] == "EACd"; }) && input::composition().empty(), "so does tab");
    report(run([] { return texts[2] == "pq"; }) && method->keys == asked + 1, "it doesn't see what's typed into a password box, however fast that comes");

    static const char* const name = "Other texts";
    windows::open(name, t_vec2(320.f, 200.f), [] { draw_texts("other texts", "More", &texts[1], false); });
    run([] { return windows::state(name) != nullptr; });
    settle();
    texts[0].clear();
    click(box.GetCenter());
    key("f");
    ok = composes("f", "");
    const auto more = [] {
        const ui::meanwhile in(windows::state(name));
        return box_of("More");
    };
    click(more().GetCenter());
    ok &= run([] { return texts[0] == "f"; });
    key("g space");
    report(ok && run([] { return texts[1] == "G"; }) && texts[0] == "f", "each window has its own, and one that loses the focus keeps what was there");
    windows::close(name);
    settle();

    texts[0].clear();
    click(box.GetCenter());
    key("h");
    ok = composes("h", "");
    method->stop();
    ok &= composes("", "h");
    key("i");
    report(ok && composes("", "hi"), "when it stops what was put together stays, and the keys type letters");
    method->start();
    run([] { return false; }, 1.f); // it's looked for once in a while
    key("j");
    report(composes("j", "hi"), "it's found again");
    method->hangs = true;
    key("k");
    ok = !run([] { return texts[0] != "hi"; }, 1.f);
    report(ok && run([] { return texts[0] == "hijk"; }, 5.f), "when it doesn't answer the keys type letters after a while");
    method->hangs = false;
    run([] { return false; }, 0.5f);
    key("l");
    report(composes("l", "hijk"), "until it does");
    key("space");
    settle();
    accessibility::listen(false);
}
static void screen_readers(const t_rect& rect) { // like orca, see screen_reader.h
    shown = draw_form;
    platform::set_window_rect(rect);
    settle();
    report(!accessibility::active && !reader->knows_app(), "nothing is described as long as nobody turned a screen reader on");
    bool ok = !accessibility::less_motion && !accessibility::more_contrast;
    const auto follows = [&](const std::vector<t_screen_reader::t_setting>& settings, bool motion, bool contrast) {
        reader->set(settings);
        ok &= run([&] { return accessibility::less_motion == motion && accessibility::more_contrast == contrast; });
    };
    follows({ { "org.freedesktop.appearance", "reduced-motion", "u", 1 } }, true, false);
    follows({ { "org.freedesktop.appearance", "contrast", "u", 1 }, { "org.gnome.desktop.interface", "enable-animations", "b", 0 } }, true, true);
    follows({ { "org.gnome.desktop.a11y.interface", "high-contrast", "b", 1 }, { "org.gnome.desktop.interface", "enable-animations", "b", 1 } }, false, true);
    follows({ { "org.kde.kdeglobals.KDE", "AnimationDurationFactor", "s", 0 } }, true, false);
    follows({ { "org.kde.kdeglobals.KDE", "AnimationDurationFactor", "s", 1 } }, false, false);
    report(ok, "less motion and more contrast follow the desktop's settings");
    settle();
    reader->turn(true);
    report(run([] { return reader->knows_app(); }) && !accessibility::active, "then it's among the apps a reader knows, which costs nothing until one asks");
    meanwhile([] {
        using t = t_screen_reader;
        const std::vector<std::string> windows = reader->children(t::root);
        expect(windows.size() == 1 && reader->name(windows[0]) == "CelosUI window checks" && reader->role(windows[0]) == t::frame, "it has the window");
        const std::string push = reader->find("Push"), wifi = reader->find("Wifi"), volume = reader->find("Volume"), text = reader->find("Note");
        expect(!push.empty() && !wifi.empty() && !volume.empty() && !text.empty(), "and the widgets in it by their names");
        expect(reader->role(push) == t::push_button && reader->role(wifi) == t::toggle_button && reader->role(volume) == t::slider && reader->role(text) == t::entry, "and what they are");
        expect(reader->at(reader->place(push).GetCenter()) == push, "the button is where it says");
        expect(reader->press(push) && wait([] { return pushed == 1; }), "it can be pressed");

        reader->listen();
        expect(!reader->is(wifi, t::pressed) && reader->press(wifi) && wait([&] { return reader->is(wifi, t::pressed); }), "a toggle says whether it's on, and is switched");
        expect(wait([&] { return reader->heard(wifi + " Object StateChanged pressed 1 0 "); }), "which is told to who listens");
        expect(reader->value(volume) == 20.0 && reader->set(volume, 60.0) && wait([&] { return reader->value(volume) == 60.0; }), "a slider is read and set");
        expect(reader->set(volume, 1000.0) && wait([&] { return reader->value(volume) == 100.0; }), "not past its end, but that's no error: orca wouldn't survive one");

        expect(reader->text(text, 0, -1) == "two words" && reader->part(text, 5, 1) == "words 4 9" && reader->part(text, 5, 0) == "o 5 6", "a text box is read by words and letters");
        expect(reader->write(text, "three") && wait([&] { return reader->text(text, 0, -1) == "three"; }), "and written to");
        expect(reader->focus(text) && wait([&] { return reader->is(text, t::focused); }) && wait([&] { return reader->heard(text + " Object StateChanged focused 1 0 "); }), "the keyboard can be sent to it");
        key("End 5");
        expect(wait([&] { return reader->heard(text + " Object TextChanged insert 5 1 5"); }), "what's typed there is told");

        std::string error;
        reader->ask("/org/a11y/atspi/accessible/1/2", "org.a11y.atspi.Accessible", "GetRole", "", {}, &error);
        bool ok = error == "org.freedesktop.DBus.Error.UnknownObject";
        reader->ask(push, "org.a11y.atspi.Component", "GetExtents", "s", {}, &error);
        ok &= error == "org.freedesktop.DBus.Error.InvalidArgs";
        reader->ask(push, "org.a11y.atspi.Component", "GetExtents", "u", {}, &error); // without what it says it has
        ok &= error == "org.freedesktop.DBus.Error.InvalidArgs";
        reader->ask(push, "org.a11y.atspi.Nonsense", "", "", {}, &error);
        ok &= error == "org.freedesktop.DBus.Error.UnknownMethod";
        expect(ok && reader->name(push) == "Push", "nonsense gets an error, and nothing else happens");
        reader->ask("/", "org.freedesktop.DBus.Peer", "Ping", "", {}, &error);
        expect(error.empty(), "asked whether it's still there it says so, or newer systems forget it");
    });
    reader->turn(false);
    report(run([] { return !accessibility::active && !reader->knows_app(); }), "turned off again nothing is described");
    shown = draw;
    core::edit(0);
    settle();
}
#endif

int main() {
#ifdef _WIN32
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#else
    t_input_method types;
    method = &types;
    t_screen_reader reads;
    reader = &reads;
#endif
    initialize::context();
    platform::resizable = true;
    int messages = 0;
    platform::on_message = [&](unsigned int, uintptr_t, intptr_t, intptr_t&) { messages++; return false; };
    if (!platform::create("CelosUI window checks", t_vec2(100.f, 100.f), t_vec2(500.f, 400.f))) {
        printf("there's no window to check, skipped\n");
        return 77;
    }
    initialize::fonts();
    const bool hidden = !shows() && platform::poll() && !shows();
    ui::render(draw_square);
    const bool shown_then = shows();
    const auto square = [] { return (on_screen(platform::window_rect().Min + t_vec2(150.f, 150.f)) & 0xFFFFFF) == IM_COL32(0, 255, 0, 0); };
    report(hidden && shown_then && run(square, 3.f, draw_square), "a window opens with its first frame in it");
    settle();
    report(is(platform::window_normal) && close_to(ui::size, t_vec2(500.f, 400.f) * style::scale), "at its size");
#ifdef _WIN32
    report(messages > 0, "on_message sees windows' messages");
    platform::set_blur(false);
    const HWND behind = red_window(50, 50, 700, 600);
    report(shows_square_over_red(), "what it draws is on the screen, and what's behind shows through the rest");
    platform::lose_device("a check");
    report(shows_square_over_red() && platform::devices_restored == 1, "and again after the graphics device was lost");
    DestroyWindow(behind);
    platform::set_blur(true);

    shown = draw_form;
    t_reader reader;
    read(reader, read_form);
    shown = draw;
    core::edit(0);
#endif

    platform::lose_device("a check");
    const int restored = platform::devices_restored;
    report(run([&] { return platform::devices_restored == restored + 1; }) && is(platform::window_normal), "a lost graphics device is made again");
    settle();

    ui::size = t_vec2(600.f, 450.f);
    report(run([] { return close_to(platform::window_rect().GetSize(), t_vec2(600.f, 450.f)); }) && is(platform::window_normal), "changing ui::size resizes the window");
    platform::set_window_rect(t_rect(150.f, 120.f, 700.f, 520.f));
    report(run([] { return close_to(platform::window_rect(), t_rect(150.f, 120.f, 700.f, 520.f)); }), "it can be placed");
    settle();
    const t_rect rect = platform::window_rect();

    shown = draw_moving;
    settle();
    int different = 0, most = 0; // pixels
    for (int round = 0; round < 6; round++) {
        for (int i = 0; i < 9; i++) {
            moved++;
            ui::render(shown);
            platform::poll();
            most = ImMax(most, platform::frame_stats.drawn_pixels);
        }
        const auto rest = [] { run([] { return false; }, 0.15f); }; // it's on the screen then
        rest();
        const std::vector<t_rgba> in_parts = on_screen(platform::window_rect());
        core::changes::only = false;
        for (int i = 0; i < 4; i++) { // for all of the window's images
            ui::redraw();
            ui::render(shown);
        }
        core::changes::only = true;
        rest();
        const std::vector<t_rgba> whole = on_screen(platform::window_rect());
        for (size_t i = 0; i < whole.size(); i++)
            different += in_parts.size() != whole.size() || in_parts[i] != whole[i];
        moved++;
        ui::render(shown);
    }
    const int percent = (int)(100.f * most / rect.GetWidth() / rect.GetHeight());
    report(different == 0 && percent < 20, "drawn only where it changed, " + std::to_string(percent) + "% of it at most, the screen shows the same as drawn as a whole");
    if (different)
        printf("         %d pixels are different\n", different);
    shown = draw;
    settle();

    platform::maximize();
    report(run([&] { return is(platform::window_maximized) && ui::size.x > rect.GetWidth() && ui::size.y > rect.GetHeight(); }), "it's maximized");
    settle();
    const t_rect maximized = platform::window_rect();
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
#ifndef _WIN32
    const Atom other = XInternAtom(display, "CELOSUI_CHECKS", False); // glfw's way of bringing it back hangs on gnome when anything else happens to it then
    XChangeProperty(display, (Window)platform::native_window(), other, other, 8, PropModeReplace, (const unsigned char*)"x", 1);
    XSync(display, False);
#endif
    platform::restore();
    report(run([&] { return is(platform::window_normal) && close_to(platform::window_rect(), rect); }), "and it comes back");
    settle();

    const float scale = style::scale;
    style::set_scale(scale * 1.25f);
    report(run([&] { return close_to(platform::window_rect().GetSize(), rect.GetSize() * 1.25f); }), "it follows the scale");
    style::set_scale(scale);
    report(run([&] { return close_to(platform::window_rect().GetSize(), rect.GetSize()); }), "both ways");
    style::set_scale(scale * 0.5f);
    report(run([&] { return close_to(platform::window_rect().GetSize(), rect.GetSize() * 0.5f); }), "and to less than its smallest size was before");
    style::set_scale(scale);
    run([&] { return close_to(platform::window_rect().GetSize(), rect.GetSize()); });
    settle();

#ifndef _WIN32
    int resizes = 0; // by somebody else, the frame's image already has the new size while the window's event is still on its way
    t_vec2 resized;
    const auto resize = [&] {
        resized = t_vec2(400.f + resizes * 37 % 300, 300.f + resizes * 23 % 200);
        XResizeWindow(display, (Window)platform::native_window(), (unsigned int)resized.x, (unsigned int)resized.y);
        XFlush(display);
        return ++resizes == 30;
    };
    report(run(resize, 10.f) && run([&] { return is(platform::window_normal) && close_to(ui::size, resized); }), "it can be resized while it draws");
    settle();
#endif

    // the mouse
    platform::set_window_rect(rect);
    settle();
    const auto expect = [&](t_rect goal, const std::string& what) {
        report(close_to(platform::window_rect(), goal) && close_to(ui::size, goal.GetSize()), what);
        platform::set_window_rect(rect);
        settle();
    };
    for (const std::string also : { "", ", in a ui from the right too" }) {
        ui::right_to_left = !also.empty();
        pull(rect.Min + t_vec2(200.f, 20.f), t_vec2(40.f, 60.f));
        report(!input::mouse_down(input::left) && !platform::key_held(keys::mouse_left), "the button is up again once the titlebar was let go of" + also);
        expect(t_rect(rect.Min + t_vec2(40.f, 60.f), rect.Max + t_vec2(40.f, 60.f)), "which moves it" + also);
        const t_vec2 out(-rect.Min.x - 150.f, 40.f);
        pull(rect.Min + t_vec2(200.f, 20.f), out);
        expect(t_rect(rect.Min + out, rect.Max + out), "past the edge of the screen too" + also);
        pull(t_vec2(rect.Max.x - 2.f, rect.Min.y + 200.f), t_vec2(80.f, 30.f));
        expect(t_rect(rect.Min, rect.Max + t_vec2(80.f, 0.f)), "the right edge makes it wider" + also);
        pull(rect.Min + t_vec2(2.f, 2.f), t_vec2(-60.f, -40.f));
        expect(t_rect(rect.Min - t_vec2(60.f, 40.f), rect.Max), "the top left corner pulls both, the others stay" + also);
        pull(rect.Max - t_vec2(2.f, 2.f), t_vec2(-300.f, -280.f));
        expect(t_rect(rect.Min, rect.Min + platform::min_size * style::scale), "not smaller than its smallest size" + also);
    }
    ui::right_to_left = false;
    for (const bool left : { false, true }) {
        report_fits(rect, left);
        platform::set_window_rect(rect);
        settle();
    }

    float furthest = 0.f;
    for (int i = 0; i < 4; i++) {
        mouse_to(rect.Min + t_vec2(200.f, 20.f));
        flick();
        mouse_to(rect.Min + t_vec2(350.f, 170.f));
        settle();
        const t_vec2 off = platform::window_rect().Min - rect.Min;
        furthest = ImMax(furthest, ImMax(fabsf(off.x), fabsf(off.y)));
    }
    report(furthest <= 12.f && platform::window_rect().GetSize().x == rect.GetWidth(), "let go of right away it doesn't stick to the mouse");
    platform::set_window_rect(rect);
    settle();

    mouse_to(rect.Min + t_vec2(200.f, 20.f));
    for (int i = 0; i < 2; i++) {
        mouse_button(true);
        mouse_button(false);
    }
    report(run([] { return is(platform::window_maximized); }), "a double click on the titlebar maximizes it");
    settle();
    const t_vec2 held(maximized.Min.x + maximized.GetWidth() * 0.5f, maximized.Min.y + 20.f);
    pull(held, t_vec2(30.f, 100.f));
    const t_rect now = platform::window_rect();
    report(is(platform::window_normal) && close_to(now.GetSize(), rect.GetSize()) && fabsf(now.GetCenter().x - held.x - 30.f) <= 2.f && fabsf(now.Min.y - maximized.Min.y - 100.f) <= (ours ? 2.f : 12.f), "pulling it down brings its own size back, under the mouse");

    // held at the edge of the screen
    const platform::t_screen screen = platform::screen_at(rect.Min);
    const t_vec2 center(IM_TRUNC(screen.work.GetCenter().x), IM_TRUNC(screen.work.GetCenter().y));
    if (!ours)
        printf("this window manager snaps windows its own way, that isn't checked\n");
    else {
        platform::set_window_rect(rect);
        settle();
#ifdef _WIN32
        const HWND behind = red_window((int)center.x, (int)screen.all.Min.y, (int)(screen.all.Max.x - center.x), (int)screen.all.GetHeight());
#endif
        shown = draw_square;
        settle();
        const style::t_look::t_snap& look = style::themes::active.snap;
        const t_vec2 corner = t_vec2(center.x, screen.work.Min.y) + t_vec2(look.gap, look.gap) * style::scale; // of the preview, at the top left of the right half
        const t_vec2 border = corner + t_vec2(0.f, 60.f), inside = corner + t_vec2(60.f, 60.f);
        const t_rgba border_before = on_screen(border), inside_before = on_screen(inside);
        const auto tinted = [](t_rgba now, t_rgba before, const t_vec4& color, bool always = false) { // a compositor mixes them
            const t_vec4 under = t_color(before).Value, is = t_color(now).Value;
            const float amount = see_through ? color.w : always ? 1.f : 0.f;
            const auto close = [&](float is, float under, float color) { return fabsf(is - (under + (color - under) * amount)) < 0.02f; };
            return close(is.x, under.x, color.x) && close(is.y, under.y, color.y) && close(is.z, under.z, color.z);
        };
        const t_vec2 from = rect.Min + t_vec2(200.f, 20.f);
        hold(from, t_vec2(screen.all.Max.x - 1.f, screen.all.GetCenter().y) - from);
        const auto report_colors = [&](bool ok, const char* what) {
            report(ok, what);
            if (!ok)
                printf("         on the screen: %06x became %06x at its border, %06x became %06x inside\n", border_before, on_screen(border), inside_before, on_screen(inside));
        };
        report_colors(run([&] { return tinted(on_screen(border), border_before, look.border.get(), true) && tinted(on_screen(inside), inside_before, look.fill.get()); }), "held at the right edge a preview shows that half");
        report(on_screen(platform::window_rect().Min + t_vec2(150.f, 150.f)) == IM_COL32(0, 255, 0, 0), "under the window, not over it");
        mouse_to(screen.all.GetCenter());
        report_colors(run([&] { return tinted(on_screen(border), border_before, {}) && tinted(on_screen(inside), inside_before, {}); }), "pulled away it's gone");
        mouse_button(false);
        shown = draw;
#ifdef _WIN32
        DestroyWindow(behind);
#endif
        settle();
    }

    if (ours) { // and dropped there
        const auto drop = [&](t_vec2 at, t_rect goal, const char* what) {
            platform::set_window_rect(rect);
            settle();
            const t_vec2 from = rect.Min + t_vec2(200.f, 20.f);
            pull(from, at - from);
            report(close_to(platform::window_rect(), goal) && close_to(ui::size, goal.GetSize()), what);
        };
        drop(t_vec2(screen.all.Max.x - 1.f, screen.all.GetCenter().y), t_rect(t_vec2(center.x, screen.work.Min.y), screen.work.Max), "dropped at the right edge it fills that half");
        drop(t_vec2(screen.all.Min.x, screen.all.Min.y + 5.f), t_rect(screen.work.Min, center), "in the top left corner a quarter");
        drop(t_vec2(screen.all.Min.x, screen.all.GetCenter().y), t_rect(screen.work.Min, t_vec2(center.x, screen.work.Max.y)), "at the left edge that half");
        pull(screen.work.Min + t_vec2(200.f, 20.f), t_vec2(100.f, 100.f));
        report(close_to(platform::window_rect().GetSize(), rect.GetSize()), "pulled away it has its own size again");
        drop(t_vec2(screen.all.GetCenter().x, screen.all.Min.y), maximized, "at the top it's maximized");
        report(is(platform::window_maximized), "really");
        platform::restore();
        run([] { return is(platform::window_normal); });
    }
    platform::set_window_rect(rect);
    settle();

#ifdef _WIN32
    const auto windows_key = [](BYTE key) {
        keybd_event(VK_LWIN, 0, 0, 0);
        keybd_event(key, 0, KEYEVENTF_EXTENDEDKEY, 0);
        keybd_event(key, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
        keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
    };
    click(rect.Min + t_vec2(200.f, 20.f)); // it has the keyboard then
    windows_key(VK_UP);
    report(run([] { return is(platform::window_maximized); }) && close_to(platform::window_rect(), maximized), "win+up maximizes it");
    settle();
    windows_key(VK_DOWN);
    report(run([&] { return is(platform::window_normal) && close_to(platform::window_rect(), rect); }), "win+down brings it back");
    settle();
    windows_key(VK_LEFT);
    report(run([&] { return close_to(platform::window_rect(), t_rect(screen.work.Min, t_vec2(center.x, screen.work.Max.y))); }), "win+left snaps it to the left half");
    settle();
    keybd_event(VK_ESCAPE, 0, 0, 0); // windows may offer other windows for the other half
    keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
    settle();
    pull(platform::window_rect().Min + t_vec2(200.f, 20.f), t_vec2(100.f, 100.f));
    report(close_to(platform::window_rect().GetSize(), rect.GetSize()), "and pulling it away gives it its own size");
    platform::set_window_rect(rect);
    settle();
#endif

    // the titlebar's buttons
    style::titlebar::buttons = true;
    const auto button = [](int from_right) {
        const float size = IM_TRUNC(style::titlebar::button_size), gap = IM_TRUNC((style::titlebar::height - size) * 0.5f);
        const t_rect now = platform::window_rect();
        return t_vec2(now.Max.x - gap - size * 0.5f - from_right * (size + IM_TRUNC(gap * 0.5f)), now.Min.y + gap + size * 0.5f);
    };
    const auto press = [&](int from_right) { click(button(from_right)); };
#ifdef _WIN32
    settle();
    const DWORD corners = 1;
    const bool layouts = SUCCEEDED(DwmSetWindowAttribute((HWND)platform::native_window(), 33, &corners, sizeof(corners))); // since windows 11, see platform::create()
    const auto part = [&](t_vec2 pos) { return SendMessageW((HWND)platform::native_window(), WM_NCHITTEST, 0, MAKELPARAM((int)pos.x, (int)pos.y)); };
    report(part(button(1)) == (layouts ? HTMAXBUTTON : HTCLIENT) && part(button(0)) == HTCLIENT && part(button(2)) == HTCLIENT, layouts ? "windows knows where the maximize button is, for its layouts" : "this windows has no layouts");
#endif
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

#ifndef _WIN32
    { // what a window manager does that waits for a frame of the new size before it shows either
        int major, minor;
        XSyncInitialize(display, &major, &minor);
        const std::vector<long> counter = property<long>((Window)platform::native_window(), "_NET_WM_SYNC_REQUEST_COUNTER");
        const auto count = [&] {
            XSyncValue value = {};
            if (!counter.empty())
                XSyncQueryCounter(display, (XSyncCounter)counter[0], &value);
            return (unsigned int)XSyncValueLow32(value);
        };
        const unsigned int next = count() + 1;
        XEvent asks = {};
        asks.xclient.type = ClientMessage;
        asks.xclient.window = (Window)platform::native_window();
        asks.xclient.message_type = XInternAtom(display, "WM_PROTOCOLS", False);
        asks.xclient.format = 32;
        asks.xclient.data.l[0] = (long)XInternAtom(display, "_NET_WM_SYNC_REQUEST", False);
        asks.xclient.data.l[2] = next;
        const t_vec2 wider = rect.GetSize() + t_vec2(30.f, 20.f);
        XSendEvent(display, asks.xclient.window, False, NoEventMask, &asks);
        XResizeWindow(display, asks.xclient.window, (unsigned int)wider.x, (unsigned int)wider.y);
        XFlush(display);
        report(!counter.empty() && run([&] { return count() == next; }) && close_to(ui::size, wider), "a window manager that waits for a frame of the new size hears once it's on the screen");
    }
#endif

    links(rect);
#ifdef _WIN32
    typing(rect);
#else
    input_methods(rect);
    screen_readers(rect);
#endif
    several_windows(rect);
    press(0);
    report(!platform::poll(), "the last one closes it, which ends the loop, with another window still open");
    printf("%d broken\n", broken);
    platform::destroy();
    initialize::destroy();
    return broken ? 1 : 0;
}
