#include "../ui/ui.h"
#include "../ui/system/paths.h"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#include <UIAutomation.h>
#include <dwmapi.h>
#include <wrl/client.h>
#include "giver_win32.h"
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>
#include <X11/extensions/sync.h>
#include "desktop.h"
#include "giver.h"
#include "input_method.h"
#include "small_panel.h"
#endif

// checks a real window: its size, maximized and full screen, and moving and resizing it with the real mouse. it takes the
// mouse for a few seconds, so it's only built with CELOSUI_WINDOW_TESTS. on linux it needs xdotool and a window manager, try
// openbox and another one: most move the window themselves (see platform::drag()), in openbox celosui does

using namespace celosia;

static int broken = 0;

static void report(bool ok, const std::string& what) {
    const t_rect rect = platform::window_rect();
    printf("%-8s %s (%.0f,%.0f %.0fx%.0f)\n", ok ? "ok" : "BROKEN", what.c_str(), rect.min.x, rect.min.y, rect.width(), rect.height());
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
    core::drawlist()->fill_rect(t_vec2(100.f, 100.f), t_vec2(200.f, 200.f), rgba(0, 255, 0, 255));
    window::end();
}

static int moved = 0;
static void draw_moving() { // in front of glass and behind it, nothing's see-through
    window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
    t_drawlist* const list = core::drawlist();
    list->fill_rect(t_vec2(0.f, 0.f), ui::size, rgba(40, 60, 80, 255));
    const t_vec2 at((float)(moved * 53 % 400), (float)(moved * 31 % 300));
    list->fill_rect(at, at + t_vec2(40.f, 40.f), rgba(255, 200, 0, 255));
    effects::blur(list, t_vec2(120.f, 80.f), t_vec2(360.f, 260.f), t_color(1.f, 1.f, 1.f, 0.1f), 8.f, 14.f);
    list->fill_rect(ui::size - at - t_vec2(60.f, 30.f), ui::size - at - t_vec2(30.f, 10.f), rgba(255, 255, 255, 255));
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
    const int width = (int)rect.width(), height = (int)rect.height();
    std::vector<t_rgba> pixels((size_t)width * height);
    BITMAPINFO info = { { sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB } };
    const HDC screen = GetDC(nullptr), copy = CreateCompatibleDC(screen);
    const HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    const HGDIOBJ before = SelectObject(copy, bitmap);
    BitBlt(copy, 0, 0, width, height, screen, (int)rect.min.x, (int)rect.min.y, SRCCOPY);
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
    return rgba(pixel >> 16 & 0xFF, pixel >> 8 & 0xFF, pixel & 0xFF, 0);
}
static std::vector<t_rgba> on_screen(const t_rect& rect) { // 0xRRGGBB, a row after the other
    XImage* image = XGetImage(display, DefaultRootWindow(display), (int)rect.min.x, (int)rect.min.y, (unsigned int)rect.width(), (unsigned int)rect.height(), AllPlanes, ZPixmap);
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
static std::atomic<bool> has_files = false; // a table with them in place of the rest
static void draw_files() {
    struct t_file { std::string name; int size; };
    static const std::vector<t_file> files = [] {
        std::vector<t_file> out;
        for (int i = 0; i < 300; i++)
            out.push_back({ "File " + std::to_string(i), i * 7 % 300 });
        return out;
    }();
    static widgets::t_picked_rows picked;
    widgets::table("Files", files, { { "Name", &t_file::name }, { "Size", &t_file::size } }, { .picked = &picked, .height = 200.f });
}
static void draw_form() {
    static bool wifi = false;
    static float volume = 20.f;
    window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
    render::groupbox::area(t_rect(t_vec2(0.f, 0.f), ui::size));
    render::groupbox::begin("Form");
    if (has_files)
        draw_files();
    else {
        pushed += widgets::button("Push");
        widgets::toggle("Wifi", &wifi);
        widgets::slider_float("Volume", &volume, 0.f, 100.f);
        widgets::text_box("Note", &note);
    }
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
        const t_vec2 corner = platform::window_rect().min;
        const COLORREF outside = on_screen(corner + t_vec2(300.f, 300.f));
        if (on_screen(corner + t_vec2(150.f, 150.f)) == RGB(0, 255, 0) && GetRValue(outside) >= GetGValue(outside) + 50 && GetRValue(outside) >= GetBValue(outside) + 50)
            return true;
    }
    const t_vec2 corner = platform::window_rect().min;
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

struct t_listener : IUIAutomationEventHandler { // to what's told while it goes on
    using t_told = std::set<std::pair<EVENTID, std::wstring>>; // each of them comes twice in the process that tells it, but only once in others
    std::atomic<ULONG> holders = 1;
    std::mutex mutex;
    t_told told; // and what about
    virtual ~t_listener() = default;
    ULONG STDMETHODCALLTYPE AddRef() override { return ++holders; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --holders;
        if (left == 0)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID wanted, void** out) override {
        const bool has = wanted == __uuidof(IUnknown) || wanted == __uuidof(IUIAutomationEventHandler);
        *out = has ? static_cast<IUIAutomationEventHandler*>(this) : nullptr;
        if (has)
            AddRef();
        return has ? S_OK : E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE HandleAutomationEvent(IUIAutomationElement* about, EVENTID event) override {
        BSTR name = nullptr;
        about->get_CurrentName(&name);
        const std::lock_guard lock(mutex);
        told.emplace(event, name ? name : L"");
        SysFreeString(name);
        return S_OK;
    }
    bool heard(const t_told& all) {
        return wait([&] {
            const std::lock_guard lock(mutex);
            return told == all;
        });
    }
};

static void read_files(t_reader& reader) { // the rows and columns of a table
    has_files = true;
    const ComPtr<IUIAutomationElement> table = reader.find(L"Files"), size = reader.find(L"Size"), row = reader.find(L"File 2, 14");
    CONTROLTYPEID types[3] = {};
    for (int i = 0; const ComPtr<IUIAutomationElement>& one : { table, size, row })
        if (one)
            one->get_CurrentControlType(&types[i++]);
    expect(types[0] == UIA_DataGridControlTypeId && types[1] == UIA_HeaderItemControlTypeId && types[2] == UIA_DataItemControlTypeId, "a table is one, with the names of its columns and its rows");
    if (!table || !size || !row)
        return;

    const auto called = [](const ComPtr<IUIAutomationElement>& element) {
        BSTR out = nullptr;
        if (element)
            element->get_CurrentName(&out);
        const std::wstring name(out ? out : L"");
        SysFreeString(out);
        return name;
    };
    const auto first_of = [&](const ComPtr<IUIAutomationElementArray>& all, int count) { // what the first one is called, when there are that many
        int length = 0;
        ComPtr<IUIAutomationElement> one;
        if (all && SUCCEEDED(all->get_Length(&length)) && length == count)
            all->GetElement(0, &one);
        return called(one);
    };
    ComPtr<IUIAutomationGridPattern> grid;
    ComPtr<IUIAutomationTablePattern> names;
    table->GetCurrentPatternAs(UIA_GridPatternId, IID_PPV_ARGS(&grid));
    table->GetCurrentPatternAs(UIA_TablePatternId, IID_PPV_ARGS(&names));
    int rows = 0, columns = 0;
    ComPtr<IUIAutomationElementArray> all;
    expect(grid && names && SUCCEEDED(grid->get_CurrentRowCount(&rows)) && SUCCEEDED(grid->get_CurrentColumnCount(&columns)) && rows == 300 && columns == 2
        && SUCCEEDED(names->GetCurrentColumnHeaders(&all)) && first_of(all, 2) == L"Name", "it says how many of them there are");

    const auto cell = [&](int at_row, int at_column) {
        ComPtr<IUIAutomationElement> out;
        if (grid)
            grid->GetItem(at_row, at_column, &out);
        return out;
    };
    ComPtr<IUIAutomationGridItemPattern> place;
    ComPtr<IUIAutomationTableItemPattern> under;
    if (const ComPtr<IUIAutomationElement> one = cell(2, 1)) {
        one->GetCurrentPatternAs(UIA_GridItemPatternId, IID_PPV_ARGS(&place));
        one->GetCurrentPatternAs(UIA_TableItemPatternId, IID_PPV_ARGS(&under));
    }
    int at_row = -1, at_column = -1;
    ComPtr<IUIAutomationElement> in;
    ComPtr<IUIAutomationElementArray> above;
    expect(called(cell(2, 1)) == L"14" && place && under && SUCCEEDED(place->get_CurrentRow(&at_row)) && SUCCEEDED(place->get_CurrentColumn(&at_column)) && at_row == 2 && at_column == 1
        && SUCCEEDED(place->get_CurrentContainingGrid(&in)) && called(in) == L"Files" && SUCCEEDED(under->GetCurrentColumnHeaderItems(&above)) && first_of(above, 1) == L"Size", "a cell is found by its place, and says where it is and what its column is called");
    expect(!cell(299, 0), "there's none in a row that doesn't show");

    ComPtr<IUIAutomationSelectionPattern> selection;
    ComPtr<IUIAutomationSelectionItemPattern> first, second;
    table->GetCurrentPatternAs(UIA_SelectionPatternId, IID_PPV_ARGS(&selection));
    row->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&first));
    if (const ComPtr<IUIAutomationElement> other = reader.find(L"File 3, 21"))
        other->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&second));
    const auto picked = [&](int count, const wchar_t* name) { // so many, the first of them being that one
        return wait([&] {
            ComPtr<IUIAutomationElementArray> now;
            return SUCCEEDED(selection->GetCurrentSelection(&now)) && first_of(now, count) == name;
        });
    };
    BOOL many = FALSE;
    ComPtr<t_listener> listener;
    listener.Attach(new t_listener);
    for (const EVENTID event : { UIA_SelectionItem_ElementSelectedEventId, UIA_SelectionItem_ElementAddedToSelectionEventId, UIA_SelectionItem_ElementRemovedFromSelectionEventId })
        reader.automation->AddAutomationEventHandler(event, table.Get(), (TreeScope)(TreeScope_Element | TreeScope_Children | TreeScope_Descendants), nullptr, listener.Get());
    expect(selection && first && second && SUCCEEDED(selection->get_CurrentCanSelectMultiple(&many)) && many && SUCCEEDED(first->Select()) && picked(1, L"File 2, 14")
        && SUCCEEDED(second->AddToSelection()) && picked(2, L"File 2, 14") && SUCCEEDED(first->RemoveFromSelection()) && picked(1, L"File 3, 21"), "several rows can be picked, and let go of again");
    expect(listener->heard({ { UIA_SelectionItem_ElementSelectedEventId, L"File 2, 14" }, { UIA_SelectionItem_ElementAddedToSelectionEventId, L"File 3, 21" },
        { UIA_SelectionItem_ElementRemovedFromSelectionEventId, L"File 2, 14" } }), "which is told to who listens, too");
    reader.automation->RemoveAllEventHandlers();

    ComPtr<IUIAutomationInvokePattern> press;
    size->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&press));
    const auto sorted = [&] {
        BSTR out = nullptr;
        size->get_CurrentItemStatus(&out);
        const bool down = out && std::wstring_view(out) == L"Descending";
        SysFreeString(out);
        return down && called(cell(285, 1)) == L"14"; // the row that was used last still shows
    };
    expect(press && SUCCEEDED(press->Invoke()) && wait(sorted), "a column that's pressed sorts, and says so");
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
    read_files(reader);
}
#endif

static void settle() { run([] { return false; }, 0.3f); }

static bool close_to(t_vec2 a, t_vec2 b) { return fabsf(a.x - b.x) <= 1.f && fabsf(a.y - b.y) <= 1.f; }
static bool close_to(t_rect a, t_rect b) { return close_to(a.min, b.min) && close_to(a.max, b.max); }
static bool is(platform::e_window_state state) { return platform::window_state() == state && close_to(platform::window_rect().size(), ui::size) && close_to(ui::size, ui::display_size); }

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
    core::drawlist()->fill_rect(t_vec2(0.f, 0.f), ui::size, rgba(255, 0, 0, 255));
    core::drawlist()->fill_rect(t_vec2(6.f, 6.f), ui::size - t_vec2(6.f, 6.f), rgba(0, 255, 0, 255));
    window::end();
}

static void report_fits(const t_rect& rect, bool left) { // pulls an edge back and forth and looks at the screen meanwhile. a frame of another size than its window's is missing a border, or has the edge that nobody pulls in another place
    const t_rgba red = 0xFF0000, green = 0x00FF00;
    const t_rect row(rect.min.x - 140.f, rect.center().y, rect.max.x + 240.f, rect.center().y + 1.f);
    const t_vec2 from(left ? rect.min.x + 2.f : rect.max.x - 2.f, row.min.y);
    const int still = (int)((left ? rect.max.x - 1.f : rect.min.x) - row.min.x);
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
            furthest = larger(furthest, off);
        }
    });
    run([&] { return done.load(); }, 20.f);
    hand.join();
    eye.join();
    mouse_button(false);
    shown = draw;
    settle();
    char text[160];
    snprintf(text, sizeof(text), "pulled by its %s edge %d%% of %d looks at the screen show a frame that fits, the other edge moves by %d pixels at most", left ? "left" : "right", fit * 100 / larger(looks, 1), looks, furthest);
    report(!waits || fit * 100 >= looks * 90, text);
}

#ifndef _WIN32
static t_desktop* reader = nullptr;
#endif

// another window of the app, both show and switch the same thing
static const char* const other_name = "Another window";
static const t_rect first_square(30.f, 100.f, 80.f, 150.f), other_square(100.f, 80.f, 200.f, 160.f); // in their windows
static std::atomic<bool> switched = false;
static void wheels(const t_rect& rect) { // on linux a touchpad has a test of its own, touchpad.cpp
    static t_vec2 turned; // to the side and up
    static bool exact, eased;
    shown = [] {
        draw();
        const t_vec2 by(input::wheel_to_side(), input::wheel());
        if (by == t_vec2())
            return;
        turned += by;
        (input::wheel_is_exact() ? exact : eased) = true;
    };
    mouse_to(rect.center());
    const auto turns = [](int down, int right, t_vec2 wanted, bool of_fingers) { // 120 is a notch
        turned = {}, exact = eased = false;
#ifdef _WIN32
        if (down)
            mouse_event(MOUSEEVENTF_WHEEL, 0, 0, (DWORD)-down, 0);
        if (right)
            mouse_event(MOUSEEVENTF_HWHEEL, 0, 0, (DWORD)right, 0);
#else
        for (int i = 0; i < abs(down + right) / 120; i++)
            if (std::system(down > 0 ? "xdotool click 5" : down < 0 ? "xdotool click 4" : right > 0 ? "xdotool click 7" : "xdotool click 6"))
                printf("xdotool didn't work\n");
#endif
        const bool there = run([&] { return fabsf(turned.x - wanted.x) < 0.001f && fabsf(turned.y - wanted.y) < 0.001f; });
        run([] { return false; }, 0.1f);
        if (!there || exact != of_fingers || eased == of_fingers)
            printf("         %.4f up and %.4f to the side%s%s\n", turned.y, turned.x, exact ? ", exact" : "", eased ? ", eased" : "");
        return there && exact == of_fingers && eased != of_fingers;
    };
    report(turns(240, 0, t_vec2(0.f, -2.f), false) && turns(-120, 0, t_vec2(0.f, 1.f), false), "a wheel turns");
    report(turns(0, 120, t_vec2(-1.f, 0.f), false) && turns(0, -120, t_vec2(1.f, 0.f), false), "and tilts");
#ifdef _WIN32
    report(turns(30, 0, t_vec2(0.f, -0.25f), false), "a fine one turns by parts of a notch");
    report(turns(37, 0, t_vec2(0.f, -37.f / 120.f * 0.65f), true) && turns(-120, 0, t_vec2(0.f, 0.65f), true), "and the fingers on a touchpad by any amount");
#endif
    shown = draw;
}

static bool other_moves = false;
static int first_frames = 0, other_frames = 0;

static void square(const t_rect& rect) {
    const t_id id = core::id("Square");
    core::add(rect, id);
    accessibility::item(accessibility::e_role::toggle, "Square", { .state = switched ? accessibility::state_on : 0u });
    if (core::button(rect, id))
        switched = !switched;
    core::drawlist()->fill_rect(rect.min, rect.max, switched ? rgba(0, 255, 0, 255) : rgba(0, 0, 255, 255));
}

static void draw_other() {
    other_frames++;
    window::begin("another", t_vec2(0.f, 0.f), ui::size);
    if (switched)
        variables::title = { "It's ", "on" };
    render::titlebar();
    square(other_square);
    if (other_moves)
        core::drawlist()->fill_rect(t_vec2(0.f, 60.f), t_vec2((float)(other_frames % 50), 70.f), white);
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
        const t_rgba color = on ? rgba(0, 255, 0, 0) : rgba(0, 0, 255, 0);
        return on_screen(platform::window_rect().min + first_square.center()) == color && on_screen(other_rect().min + other_square.center()) == color;
    };
    const auto report_both = [&](bool ok, const char* what) {
        report(ok, what);
        if (!ok && windows::is_open(other_name))
            printf("         the other one is at %.0f,%.0f, on the screen: %06x and %06x\n", other_rect().min.x, other_rect().min.y, on_screen(platform::window_rect().min + first_square.center()), on_screen(other_rect().min + other_square.center()));
    };
    shown = draw_first;
    platform::set_window_rect(rect);
    settle();
    const auto open = [] { windows::open(other_name, t_vec2(320.f, 200.f), draw_other); };
    open();
    report_both(run([&] { return windows::state(other_name) && close_to(other_rect().size(), t_vec2(320.f, 200.f) * style::scale) && shows(false); }), "another window opens over the first");
    report_both(close_to(other_rect().center(), rect.center()) && other_title() == other_name, "in the middle of it, with its title");

    click(other_rect().min + other_square.center());
    report_both(run([&] { return shows(true); }) && other_title() == "It's on", "a click in it shows in both, and a title it changes in the taskbar");
    click(rect.min + first_square.center());
    settle();
    report_both(shows(false), "and so does one in the first, which stays under it");

    const t_rect before = other_rect();
    pull(before.min + t_vec2(150.f, 20.f), t_vec2(60.f, -70.f));
    report_both(close_to(other_rect(), t_rect(before.min + t_vec2(60.f, -70.f), before.max + t_vec2(60.f, -70.f))) && close_to(platform::window_rect(), rect), "the mouse moves it, the first stays");

    mouse_to(t_vec2(rect.min.x + 5.f, rect.max.y + 60.f)); // over neither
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
    const float down = whole(style::titlebar::height);
    report(run([&] { return close_to(rect_of("Second"), before) && close_to(rect_of("Third").min, before.min + t_vec2(down, down)); }), "one that would open right over another goes a little further down");
    windows::close("Second");
    windows::close("Third");
    settle();

    const float size = whole(style::titlebar::button_size), gap = whole((style::titlebar::height - size) * 0.5f);
    click(t_vec2(moved.max.x - gap - size * 0.5f, moved.min.y + gap + size * 0.5f));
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
            return t_rect(node.rect.min + platform::window_rect().min, node.rect.max + platform::window_rect().min);
    return {};
}

#ifndef _WIN32
struct t_opener { // in place of xdg-open, it only says what it was asked to open
    std::string folder, path = getenv("PATH");
    t_opener() {
        char made[] = "/tmp/celosui_XXXXXX";
        folder = mkdtemp(made);
        std::ofstream(folder + "/xdg-open") << "#!/bin/sh\necho \"$@\" > " << folder << "/opened\n";
        std::filesystem::permissions(folder + "/xdg-open", std::filesystem::perms::owner_all);
        setenv("PATH", (folder + ":" + path).c_str(), 1);
    }
    ~t_opener() {
        setenv("PATH", path.c_str(), 1);
        std::filesystem::remove_all(folder);
    }
    bool got(const std::string& what) const {
        return run([&] {
            std::string opened;
            std::getline(std::ifstream(folder + "/opened"), opened);
            return opened == what;
        });
    }
};
#endif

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
    const t_vec2 link = box_of("a link").center();
    mouse_to(link);
    report(ui::cursor == ui::cursor_hand, "the mouse is a hand over a link");
#ifndef _WIN32
    const t_opener browser;
    click(link);
    report(browser.got("https://example.com/?a=%271%27&b=2"), "which opens in the browser");
#endif
    for (int i = 0; i < ui::cursor_count; i++)
        platform::set_cursor((ui::e_cursor)i);
    accessibility::listen(false);
}

static std::string photo;

static void pictures_from_files(const t_rect& rect) { // other threads read them, for a large one it takes longer than for the window to rest
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "celosui_window_pictures";
    std::filesystem::create_directories(folder);
    const auto make = [&folder](const char* name, unsigned char red, unsigned char green) {
        constexpr int side = 5000;
        std::vector<unsigned char> rgba((size_t)side * side * 4, 255);
        for (size_t i = 0; i < rgba.size(); i += 4)
            rgba[i] = red, rgba[i + 1] = green, rgba[i + 2] = 0;
        resources::images::save(utf8_of(folder / name), rgba, side, side);
        return utf8_of(folder / name);
    };
    const std::string red = make("red.png", 255, 0), green = make("green.png", 0, 255);
    photo.clear();
    shown = [] {
        window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
        core::set_cursor(first_square.min);
        widgets::picture(photo, first_square.size() / style::scale, { .how = widgets::picture_fills, .rounding = 0.f });
        window::end();
    };
    platform::set_window_rect(rect);
    settle();

    const float interval = std::exchange(ui::idle_interval, 5.f); // for as long it doesn't look by itself
    bool rested = false;
    const auto comes = [&](t_rgba color) {
        rested = false;
        ui::wake();
        return run([&] {
            rested |= ui::idle();
            return on_screen(platform::window_rect().min + first_square.center()) == color;
        }, 10.f);
    };
    photo = red;
    report(comes(rgba(255, 0, 0, 0)) && rested, "a window that rests shows a picture once it was read");
    photo = green;
    report(comes(rgba(0, 255, 0, 0)) && rested, "and another one");
    platform::lose_device("a check");
    ui::wake();
    report(run([] { return on_screen(platform::window_rect().min + first_square.center()) != rgba(0, 255, 0, 0); }, 10.f) && comes(rgba(0, 255, 0, 0)), "it's read again after the graphics device was lost");
    ui::idle_interval = interval;
    std::filesystem::remove_all(folder);
}

static std::vector<widgets::t_file> came;

static void draw_takes() { // files, in the first box
    window::begin("window checks", t_vec2(0.f, 0.f), ui::size);
    render::titlebar();
    render::groupbox::begin("Files");
    widgets::text_box("Message", &texts[0]);
    const std::vector<widgets::t_file> files = widgets::takes_files();
    came.insert(came.end(), files.begin(), files.end());
    widgets::text_box("Another", &texts[1]);
    render::groupbox::end();
    window::end();
}

#ifdef _WIN32
static void typing(const t_rect& rect) {
    accessibility::listen(true);
    shown = [] { draw_texts("window checks", "Text", &texts[0], true); };
    platform::set_window_rect(rect);
    settle();
    click(box_of("Text").center());
    for (const BYTE key : { (BYTE)'A', (BYTE)'B', (BYTE)VK_TAB, (BYTE)'C', (BYTE)'D' }) { // all at once, like a password manager
        keybd_event(key, 0, 0, 0);
        keybd_event(key, 0, KEYEVENTF_KEYUP, 0);
    }
    report(run([] { return texts[0] == "ab" && texts[2] == "cd"; }), "what's typed after tab goes to the next text box, however fast that comes");
    accessibility::listen(false);
}

static void files_to_pick(const t_rect& rect) { // in windows' own window
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / L"celosui fil\xEBs", file = folder / L"a pict\xFCre.png";
    fs::create_directories(folder);
    std::ofstream(file) << "a picture";
    const auto utf8 = [](const fs::path& path) {
        const std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    };
    platform::set_window_rect(rect);
    settle();
    const auto opens = [] { // and it has the keyboard, in the box for the name
        const auto window = [] { return FindWindowW(L"#32770", L"CelosUI picks"); };
        const bool open = run([&] { return window() && GetForegroundWindow() == window(); }, 15.f);
        run([] { return false; }, 1.f);
        return open;
    };
    const auto key = [](WORD key, wchar_t letter = 0) {
        for (const DWORD up : { (DWORD)0, (DWORD)KEYEVENTF_KEYUP }) {
            INPUT in = {};
            in.type = INPUT_KEYBOARD;
            in.ki.wVk = key;
            in.ki.wScan = letter;
            in.ki.dwFlags = up | (letter ? KEYEVENTF_UNICODE : 0);
            SendInput(1, &in, sizeof(in));
        }
    };
    const auto picked = [](const char* name) {
        const bool done = run([&] { return !dialog::picking(name); }, 10.f);
        const std::vector<std::string> all = done ? dialog::picked(name) : std::vector<std::string> { "never" };
        for (const std::string& path : all)
            printf("         picked: %s\n", path.c_str());
        settle();
        return all;
    };
    const auto is = [](const std::vector<std::string>& paths, const fs::path& path) {
        std::error_code error;
        const fs::path got = paths.size() == 1 ? fs::path(std::u8string(paths[0].begin(), paths[0].end())) : fs::path();
        return got.filename() == path.filename() && fs::equivalent(got.parent_path(), path.parent_path(), error);
    };

    dialog::open_file("picture", { .title = "CelosUI picks", .kinds = { { "Pictures", "png" }, { "Everything", "" } } });
    report(opens() && dialog::picking("picture"), "windows has a window to pick files in, and this one goes on");
    for (const wchar_t letter : file.wstring())
        key(0, letter);
    key(VK_RETURN);
    report(is(picked("picture"), file), "what's picked there arrives");
    dialog::save_file("drawing", { .title = "CelosUI picks", .kinds = { { "Drawings", "draw" }, { "Pictures", "png" } }, .folder = utf8(folder), .name = "flower" });
    const bool open = opens();
    key(VK_RETURN);
    report(open && is(picked("drawing"), folder / "flower.draw"), "where to save it to as well, with an ending");
    dialog::open_folder("project", { .title = "CelosUI picks", .folder = utf8(folder) });
    const bool open_again = opens();
    key(VK_ESCAPE);
    report(open_again && picked("project").empty(), "nothing when it's closed");
    fs::remove_all(folder);
}

static void given_files(const t_rect& rect) { // by other programs, see giver_win32.h
    platform::set_window_rect(rect);
    accessibility::listen(true);
    shown = draw_takes;
    texts[0].clear();
    settle();
    const t_rect box = box_of("Message"), another = box_of("Another");
    t_giver other;
    const auto over = [&other](const t_rect& where) { // whether it's taken there
        const int before = other.answers;
        int frames = 0;
        return run([&] {
            move_mouse(where.center() + t_vec2((float)(frames++ % 3), 0.f)); // a hand is never still
            return other.answers > before + 2; // the first one is about where it was
        }) && other.taken;
    };
    const auto begins = [&other](const std::vector<t_giver::t_thing>& things, bool can_wait = false) {
        other.has(things, can_wait);
        came.clear();
        move_mouse(t_vec2(5.f, 5.f));
        other.drag();
        mouse_button(true);
        run([&] { return other.begun.load(); });
    };
    const auto ends = [&other](bool drops) {
        drops ? other.drop() : other.leave();
        mouse_button(false);
        if (!run([&] { return other.finished.load(); }))
            printf("         it's still dragged, begun %d, %d answers\n", other.begun.load(), other.answers.load());
        settle();
        return other.taken.load();
    };
    const auto is = [](size_t i, const char* name, const std::string& contents) { return i < came.size() && came[i].path.empty() && came[i].name == name && std::string(came[i].contents.begin(), came[i].contents.end()) == contents; };
    const std::string text = t_giver::wide(L"\xE4");
    const wchar_t* const as_text = MAKEINTRESOURCEW(CF_UNICODETEXT);

    begins({ t_giver::files({ L"C:\\a b.txt", L"C:\\\xE4.png" }), { as_text, text } });
    report(!over(another) && over(box) && !over(another) && over(box), "another program hears where its files can go");
    report(ends(true) && came.size() == 2 && came[0].path == "C:\\a b.txt" && came[1].path == "C:\\\xC3\xA4.png" && came[1].name == "\xC3\xA4.png", "they arrive when they're dropped there, and it hears that too");
    begins({ t_giver::files({ L"C:\\a.txt" }) });
    over(another);
    report(!ends(true) && came.empty(), "not elsewhere");
    begins({ { as_text, text } });
    const bool takes_text = over(box);
    report(!ends(false) && !takes_text, "a text isn't a file");

    std::string picture(3000000, '\0');
    for (size_t i = 0; i < picture.size(); i++)
        picture[i] = (char)(i * 7 + i / 1000);
    begins({ { L"PNG", picture }, { as_text, text } });
    report(over(box) && ends(true) && is(0, "picture.png", picture), "a large picture");
    for (const bool can_wait : { false, true }) {
        begins({ t_giver::names({ { L"\xE4.txt", 0 }, { L"a folder\\b.txt", 3 }, { L"A website.url", 0 } }), { L"FileContents", picture, 0, true }, { L"FileContents", "abc and more", 1 }, { L"FileContents", "[InternetShortcut]", 2 }, { L"PNG", "a preview" } }, can_wait);
        const bool ok = over(box) && ends(true) && run([] { return !came.empty(); }) && came.size() == 2 && is(0, "\xC3\xA4.txt", picture) && is(1, "b.txt", "abc");
        report(ok && other.waited == can_wait, can_wait ? "a program that can wait goes on, and hears when they were read" : "files of a mail or a website, which aren't on the computer yet");
    }

    click(box.center());
    const auto pasted = [&](const std::vector<t_giver::t_thing>& things) {
        other.has(things);
        other.copy();
        texts[0].clear();
        came.clear();
        keybd_event(VK_CONTROL, 0, 0, 0);
        keybd_event('V', 0, 0, 0);
        keybd_event('V', 0, KEYEVENTF_KEYUP, 0);
        keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        run([] { return !came.empty() || !texts[0].empty(); });
        settle();
        return came.size();
    };
    report(pasted({ t_giver::files({ L"C:\\a.txt" }), { as_text, text } }) == 1 && came[0].path == "C:\\a.txt" && texts[0].empty(), "files that were copied elsewhere are pasted");
    report(pasted({ t_giver::names({ { L"a.txt", 0 } }), { L"FileContents", "abc", 0, true } }) == 1 && is(0, "a.txt", "abc"), "those of a mail too");
    report(pasted({ { as_text, text }, { L"PNG", picture } }) == 0 && texts[0] == "\xC3\xA4", "a text is one, also when there's a picture of it");

    // a screenshot is a bitmap, there are many kinds of them
    const auto bitmap = [](const BITMAPV5HEADER& header, size_t size, const std::vector<unsigned char>& rest) {
        std::string out((const char*)&header, size);
        return out.append(rest.begin(), rest.end());
    };
    const auto pixels = [](const std::string& what) { // in the png that comes
        std::string out;
        int width = 0, height = 0;
        const std::vector<unsigned char> rgba = came.size() == 1 ? resources::images::decode(came[0].contents.data(), (int)came[0].contents.size(), &width, &height) : std::vector<unsigned char>();
        for (size_t i = 0; i < rgba.size(); i++) {
            char one[8];
            snprintf(one, sizeof(one), "%02x", rgba[i]);
            out += one + std::string(i % 4 == 3 ? " " : "");
        }
        const bool ok = width == 2 && height == 2 && out == what;
        if (!ok)
            printf("         %dx%d %s\n", width, height, out.c_str());
        return ok;
    };
    BITMAPV5HEADER header = {};
    header.bV5Size = sizeof(BITMAPINFOHEADER);
    header.bV5Width = header.bV5Height = 2;
    header.bV5Planes = 1;
    header.bV5BitCount = 24;
    const wchar_t* const dib = MAKEINTRESOURCEW(CF_DIB), * const dibv5 = MAKEINTRESOURCEW(CF_DIBV5);
    pasted({ { dib, bitmap(header, sizeof(BITMAPINFOHEADER), { 1, 2, 3, 4, 5, 6, 0, 0, 7, 8, 9, 10, 11, 12, 0, 0 }) } });
    report(pixels("090807ff 0c0b0aff 030201ff 060504ff "), "a screenshot is a png then, the last row comes first");
    header.bV5BitCount = 8;
    header.bV5ClrUsed = 3;
    header.bV5Height = -2;
    pasted({ { dib, bitmap(header, sizeof(BITMAPINFOHEADER), { 0, 0, 0, 0, 1, 2, 3, 0, 4, 5, 6, 0, 1, 2, 0, 0, 2, 0, 0, 0 }) } });
    report(pixels("030201ff 060504ff 060504ff 000000ff "), "one with a list of colors, and the first row first");
    header.bV5Size = sizeof(BITMAPV5HEADER);
    header.bV5BitCount = 32;
    header.bV5ClrUsed = 0;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0xFF0000, header.bV5GreenMask = 0xFF00, header.bV5BlueMask = 0xFF, header.bV5AlphaMask = 0xFF000000;
    std::vector<unsigned char> rows = { 1, 2, 3, 255, 4, 5, 6, 128, 7, 8, 9, 0, 10, 11, 12, 1 };
    pasted({ { dibv5, bitmap(header, sizeof(header), rows) } });
    report(pixels("030201ff 06050480 09080700 0c0b0a01 "), "one that's see-through");
    rows.insert(rows.begin(), { 0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0, 0 });
    for (const size_t i : { 15, 19, 23, 27 })
        rows[i] = 0;
    pasted({ { dibv5, bitmap(header, sizeof(header), rows) } });
    report(pixels("030201ff 060504ff 090807ff 0c0b0aff "), "and one that only says so");
    header.bV5Width = 30000;
    pasted({ { dibv5, bitmap(header, sizeof(header), rows) } });
    report(came.empty(), "one that's cut off isn't there");
    accessibility::listen(false);
    shown = draw;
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
    click(box.center());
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
    report(box.contains(t_vec2((float)at[0], (float)at[1])) && box.contains(t_vec2((float)(at[0] + at[2]), (float)(at[1] + at[3]))), "it knows where on the screen that is");
    key("BackSpace");
    report(composes("a", ""), "a key it uses does nothing else");
    key("space c Return");
    report(composes("", "AC") && run([] { return submitted; }), "it types what's done, then enter arrives");

    key("d");
    composes("d", "AC");
    click(t_vec2(box.min.x + 12.f, box.center().y));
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
    click(box.center());
    key("f");
    ok = composes("f", "");
    const auto more = [] {
        const ui::meanwhile in(windows::state(name));
        return box_of("More");
    };
    click(more().center());
    ok &= run([] { return texts[0] == "f"; });
    key("g space");
    report(ok && run([] { return texts[1] == "G"; }) && texts[0] == "f", "each window has its own, and one that loses the focus keeps what was there");
    windows::close(name);
    settle();

    texts[0].clear();
    click(box.center());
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
static void files_to_pick(const t_rect& rect) { // in the desktop's own window, see desktop.h
    platform::set_window_rect(rect);
    settle();
    const auto asks = [](const std::string& what) {
        const bool ok = run([&] { return reader->asks(what); });
        if (!ok)
            printf("         asked for: %s\n", reader->asked_for.c_str());
        return ok;
    };
    const auto picked = [](const char* name) {
        const bool done = run([&] { return !dialog::picking(name); });
        return done ? dialog::picked(name) : std::vector<std::string> { "never" };
    };
    using t_paths = std::vector<std::string>;
    char window[32];
    snprintf(window, sizeof(window), "\"x11:%lx\"", (unsigned long)(uintptr_t)platform::native_window());
    const std::string ours = window;

    dialog::open_file("pictures", { .title = "Some pictures", .kinds = { { "Pictures", "png jp2" }, { "Everything", "" } }, .several = true, .folder = "/usr/share", .button = "Take_them" });
    report(asks("OpenFile(" + ours + " \"Some pictures\" [accept_label=\"Take__them\", multiple=1, current_folder=\"/usr/share\", filters=[(\"Pictures\" [(0 \"*.[pP][nN][gG]\"), (0 \"*.[jJ][pP]2\")]), (\"Everything\" [(0 \"*\")])]])")
        && dialog::picking("pictures"), "the desktop is asked for a window to pick files in, over this one");
    settle();
    report(dialog::picking("pictures") && dialog::picked("pictures").empty(), "nothing arrives while it's open");
    reader->pick({ "file:///usr/share/a%20picture.png", "file:///tmp/two.png" });
    report(picked("pictures") == t_paths { "/usr/share/a picture.png", "/tmp/two.png" } && dialog::picked("pictures").empty(), "then all of them do");
    dialog::open_folder("project");
    report(asks("OpenFile(" + ours + " \"Open a folder\" [directory=1])"), "a folder");
    reader->pick({});
    report(picked("project").empty(), "closed without picking any");
    dialog::save_file("drawing", { .kinds = { { "Drawings", "draw" }, { "Pictures", "png" } }, .folder = "/tmp", .name = "flower" });
    report(asks("SaveFile(" + ours + " \"Save a file\" [current_name=\"flower\", current_folder=\"/tmp\", filters=[(\"Drawings\" [(0 \"*.[dD][rR][aA][wW]\")]), (\"Pictures\" [(0 \"*.[pP][nN][gG]\")])]])"), "where to save");
    reader->pick({ "file:///tmp/celosui%20flower" }, "Pictures");
    report(picked("drawing") == t_paths { "/tmp/celosui flower.png" }, "with the ending of the kind that was picked");

    static const char* const own = "Another one##pictures";
    reader->has_portal = false;
    dialog::open_file("pictures", { .title = "Another one" });
    report(run([] { return dialog::picking("pictures") && windows::is_open(own); }), "without a portal there's a window of celosui's own");
    settle();
    windows::close(own);
    report(picked("pictures").empty() && !windows::is_open(own), "nothing arrives when that's closed");
    reader->has_portal = reader->silent = true;
    dialog::open_file("pictures", { .title = "Another one" });
    const bool waits = !run([] { return !dialog::picking("pictures") || windows::is_open(own); }, 2.f);
    report(waits && run([] { return dialog::picking("pictures") && windows::is_open(own); }, 5.f), "with one that doesn't answer it comes after 5 seconds");
    reader->end_silence();
    report(run([] { return reader->closed.starts_with("/org/freedesktop/portal/desktop/request/1_1/celosui"); }) && windows::is_open(own), "when the desktop's comes after all it's closed again");
    settle();
    windows::close(own);
    picked("pictures");
}

static void files_elsewhere(const t_rect& rect) { // in the program the user has for them, and in the file manager
    platform::set_window_rect(rect);
    settle();
    const t_opener opener;
    const std::string folder = opener.folder + "/a folder", file = folder + "/n\xC3\xB6tes.txt";
    std::filesystem::create_directory(folder);
    std::ofstream(file) << "notes";
    report(platform::open_path(file) && opener.got(file), "a file opens with the program for it");
    const auto shows = [](const std::string& what) { return run([&] { return reader->asks("ShowItems([\"file://" + what + "\"] \"\")"); }); };
    report(platform::show_in_folder(file) && shows(opener.folder + "/a%20folder/n%C3%B6tes.txt") && platform::show_in_folder(folder + "/") && shows(opener.folder + "/a%20folder"), "the file manager shows where it is");
    report(!platform::open_path(folder + "/nothing") && !platform::show_in_folder("") && opener.got(file), "nothing is opened for what isn't there");
    reader->has_file_manager = false;
    report(platform::show_in_folder(file) && opener.got(folder), "without one that can, the folder opens");
    reader->has_file_manager = true;
}

static void given_files(const t_rect& rect) { // by other programs, see giver.h
    const Window window = (Window)platform::native_window();
    platform::set_window_rect(rect);
    shown = draw;
    settle();
    report(property<Atom>(window, "XdndAware").empty(), "a window that takes no files doesn't say that it does");
    shown = draw_takes;
    accessibility::listen(true);
    texts[0].clear();
    settle();
    report(property<Atom>(window, "XdndAware") == std::vector<Atom> { 5 }, "one that does says so");

    t_giver other;
    const t_rect box = box_of("Message"), another = box_of("Another");
    const auto over = [&other](const t_rect& where) { // whether it's taken there
        const int before = other.answers;
        other.drag((Window)platform::native_window(), (int)where.center().x, (int)where.center().y);
        return run([&] { return other.answers > before; }) && other.taken;
    };
    const auto arrives = [&other](const std::string& name, const std::string& contents) { // dropped where it was last
        other.drop();
        const bool ok = run([] { return !came.empty(); }) && run([&] { return other.finished.load(); }) && other.taken && came.size() == 1 && came[0].name == name && std::string(came[0].contents.begin(), came[0].contents.end()) == contents;
        came.clear();
        return ok;
    };
    other.has({ { "text/plain", "file:///tmp/a%20b.txt" }, { "text/uri-list", "file:///tmp/a%20b.txt\r\nhttps://example.com\r\nfile:///tmp/\xC3\xA4.png\r\n" } });
    report(!over(another) && over(box) && !over(another) && over(box), "another program hears where its files can go");
    other.drop();
    report(run([] { return !came.empty(); }) && came.size() == 2 && came[0].path == "/tmp/a b.txt" && came[1].path == "/tmp/\xC3\xA4.png" && came[1].name == "\xC3\xA4.png" && run([&] { return other.finished && other.taken; }), "they arrive when they're dropped there, and it hears that too");
    came.clear();
    other.has({ { "text/uri-list", "file:///tmp/a.txt" } });
    over(another);
    other.drop();
    report(run([&] { return other.finished.load(); }) && !other.taken && came.empty(), "not elsewhere");
    other.has({ { "text/plain", "a" }, { "UTF8_STRING", "a" } });
    const bool text = over(box);
    other.leave();
    report(!text, "a text isn't a file");

    std::string picture(3000000, '\0');
    for (size_t i = 0; i < picture.size(); i++)
        picture[i] = (char)(i * 7 + i / 1000);
    other.has({ { "text/uri-list", "https://example.com/a.png" }, { "image/jpeg", "a jpeg" }, { "image/png", picture }, { "text/html", "<img>" } });
    report(over(box) && arrives("picture.png", picture), "a large picture comes in parts");
    other.has({}, t_giver::saves_at_once, "a flower.jpg");
    report(over(box) && arrives("a flower.jpg", "at once"), "one of a website is saved by the browser");
    other.has({}, t_giver::saves_later, "../\xC3\xA4.txt");
    report(over(box) && arrives("\xC3\xA4.txt", "a while later"), "also by a program that only begins once it's dropped");
    other.has({ { "application/octet-stream", "all of it" } }, t_giver::cannot, "a.txt");
    report(over(box) && arrives("a.txt", "all of it"), "or it gives what's in it");

    click(box.center());
        const auto pasted = [&](const std::vector<t_giver::t_thing>& things) {
        other.has(things);
        other.copy();
        texts[0].clear();
        came.clear();
        key("ctrl+v");
        settle();
        return came.size();
    };
    report(pasted({ { "UTF8_STRING", "/tmp/a" }, { "x-special/gnome-copied-files", "copy\nfile:///tmp/a\nfile:///tmp/b" } }) == 2 && came[1].path == "/tmp/b" && texts[0].empty(), "files that were copied elsewhere are pasted");
    report(pasted({ { "image/png", picture }, { "text/html", "<img>" } }) == 1 && came[0].name == "picture.png" && came[0].contents.size() == picture.size(), "and a picture");
    report(pasted({ { "UTF8_STRING", "\xC3\xA4" }, { "image/png", picture } }) == 0 && texts[0] == "\xC3\xA4", "a text is one, also when there's a picture of it");
    const std::string words = std::string(500000, 'a') + "b";
    pasted({ { "UTF8_STRING", words } });
    report(run([&] { return texts[0] == words; }), "a long one comes in parts too");

    other.has({ { "text/uri-list", "file:///tmp/a.txt" } });
    other.hangs = true;
    const auto takes = [](const std::function<void()>& what) { // seconds
        const auto start = std::chrono::steady_clock::now();
        what();
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
    };
    const float dragging = takes([&] {
        other.drag(window, (int)box.center().x, (int)box.center().y);
        run([] { return false; }, 0.1f);
    });
    other.leave();
    const float pasting = takes([&] { pasted({ { "UTF8_STRING", "a" } }); });
    report(dragging < 1.f && pasting < 2.f, "one that hangs is only waited for for a moment");
    other.hangs = false;
    settle();
    {
        t_giver crashes;
        crashes.has({ { "image/png", picture } });
        crashes.drag(window, (int)box.center().x, (int)box.center().y);
        run([&] { return crashes.answers > 0; });
        crashes.drop();
        crashes.crash();
    }
    settle();
    came.clear();
    other.has({ { "text/uri-list", "file:///tmp/a.txt" } });
    report(over(box) && run([&] { return other.answers > 0; }), "one that crashes does no harm");
    other.leave();
    settle();
    accessibility::listen(false);
    shown = draw;
}

static void selected_text(const t_rect& rect) { // in this program or another, the middle button types it
    platform::set_window_rect(rect);
    shown = draw_takes;
    accessibility::listen(true);
    texts[0] = "some words", texts[1].clear();
    settle();
    const t_rect box = box_of("Message"), another = box_of("Another");
    const auto middle_click = [](t_vec2 pos) {
        mouse_to(pos);
        if (std::system("xdotool click 2"))
            printf("xdotool didn't work\n");
        settle();
    };
    t_giver other;
    const auto has = [&other](const char* where, const std::string& text) { // the other program finds it there
        other.ask(where);
        return run([&] { return other.heard.load(); }) && other.told == text;
    };
    platform::set_clipboard("copied");
    other.has({ { "UTF8_STRING", "from there" } });
    other.select();
    middle_click(another.center());
    report(run([] { return texts[1] == "from there"; }), "the middle button types what's selected in another program");
    const t_vec2 word(box.min.x + 20.f, box.center().y);
    click(word);
    click(word);
    settle();
    report(has("PRIMARY", "some") && has("CLIPBOARD", "copied"), "which can type what's selected here, and what was copied stays in the clipboard");
    middle_click(another.center());
    report(run([] { return texts[1] == "from theresome"; }), "so can another text box");
    const std::string words = std::string(500000, 'a') + "b";
    other.has({ { "UTF8_STRING", words } });
    other.select();
    texts[1].clear();
    middle_click(another.center());
    report(run([&] { return texts[1] == words; }), "a long text comes in parts");
    other.has({ { "image/png", "a picture" } });
    texts[1] = "as it was";
    middle_click(another.center());
    report(texts[1] == "as it was", "what isn't a text isn't typed");
    other.has({ { "UTF8_STRING", "from there" } });
    reader->set({ { "org.gnome.desktop.interface", "gtk-enable-primary-paste", "b", 0 } });
    const bool off = run([] { return !platform::preferences().middle_pastes; });
    middle_click(another.center());
    report(off && texts[1] == "as it was", "and nothing is when that's turned off in the desktop");
    reader->set({});
    report(run([] { return platform::preferences().middle_pastes; }), "until it's on again");
    texts[1].clear();
    accessibility::listen(false);
    shown = draw;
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
        expect(reader->at(reader->place(push).center()) == push, "the button is where it says");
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

        // the rows and columns of a table
        has_files = true;
        wait([] { return !reader->find("Files").empty(); });
        const std::string table = reader->find("Files"), size = reader->find("Size"), row = reader->find("File 2, 14"), cell = reader->cell(table, 2, 1);
        expect(reader->role(table) == t::table && reader->role(size) == t::column_header && reader->role(row) == t::table_row && reader->role(cell) == t::table_cell, "a table is one, with the names of its columns, its rows and cells");
        expect(reader->number(table, "Table", "NRows") == 300 && reader->number(table, "Table", "NColumns") == 2, "it says how many of them there are");
        expect(reader->name(cell) == "14" && reader->place_in_table(cell) == table + " 2 1" && reader->columns_over(cell) == std::vector<std::string>{ size }, "a cell is found by its place, and says where it is and what's over it");
        expect(reader->cell(table, 299, 0) == t::nobody && reader->cell(table, -1, 0) == t::nobody && reader->cell(table, 2, 2) == t::nobody, "there's none in a row that doesn't show");
        const auto picked = [&](const std::vector<int>& rows) { return wait([&] { return reader->picked_rows(table) == rows; }); };
        expect(reader->pick_row(table, 2, true) && picked({ 2 }) && reader->pick_row(table, 4, true) && picked({ 2, 4 }) && reader->pick_row(table, 2, false) && picked({ 4 }), "several rows can be picked, and let go of again");
        expect(reader->press(size) && wait([&] { return reader->name(reader->cell(table, 285, 1)) == "14"; }) && wait([&] { return reader->heard(size + " Object PropertyChange accessible-description 0 0 Descending"); }), "a column that's pressed sorts, and says so");
        reader->ask(cell, "org.a11y.atspi.TableCell", "GetRowColumnSpan", "i", {}, &error);
        ok = error == "org.freedesktop.DBus.Error.InvalidArgs";
        reader->ask(size, "org.a11y.atspi.TableCell", "GetRowColumnSpan", "", {}, &error);
        ok &= error == "org.freedesktop.DBus.Error.UnknownMethod";
        for (const int number : { INT_MIN, -1, 0, 1, 2, 601, 602, INT_MAX }) {
            reader->row_at(table, number, &error);
            ok &= error.empty();
        }
        expect(ok && reader->row_at(table, 1) == -1 && reader->row_at(table, 2) == 0 && reader->row_at(table, 601) == 299 && reader->row_at(table, 602) == -1 && reader->number_of(table, 299, 1) == 601 && reader->number_of(table, 300, 0) == -1, "its cells have numbers, and the names of the columns the ones before");
    });
    has_files = false;
    reader->turn(false);
    report(run([] { return !accessibility::active && !reader->knows_app(); }), "turned off again nothing is described");
    shown = draw;
    core::edit(0);
    settle();
}
#endif

// what the app has outside of its window. on windows notifications come up in different ways, or not at all where nobody would see them

static int told = 0; // how often the user wanted to close it
static bool has_icon = false, paused = false;
static std::string seen; // what was clicked or picked
static const platform::t_icon* own_icon = nullptr; // or the app's

static void draw_outside() {
    draw();
    if (platform::stay_open(!has_icon))
        told++;
    if (!has_icon)
        return;
    if (platform::tray({ .icon = own_icon, .tip = paused ? "Paused" : "Runs", .keeps_running = true }, [] {
        if (menu::item("_Pause", "Ctrl+P", paused)) {
            paused = !paused;
            seen += "pause ";
        }
        if (menu::sub("More")) {
            if (menu::item("The end"))
                seen += "the end ";
            menu::end();
        }
        menu::separator();
        menu::item("Never", nullptr, false, false);
    })) {
        seen += "click ";
        platform::show();
    }
}

static void going_away(const t_rect& rect) {
    platform::set_window_rect(rect);
    settle();
    platform::hide();
    report(run([] { return !shows(); }) && platform::hidden() && !run(shows, 0.5f), "a hidden window isn't on the screen, and the app goes on");
    platform::minimize();
    platform::set_title("It's hidden");
    report(!run(shows, 0.3f), "whatever is done to it");
    platform::set_title("CelosUI window checks");
    platform::show();
    report(run([] { return shows() && input::focused(); }) && !platform::hidden() && run([&] { return is(platform::window_normal) && close_to(platform::window_rect(), rect); }), "it comes back where it was, with the keyboard");
    platform::hide();
    run([] { return !shows(); });
    platform::focus();
    report(run([] { return shows() && input::focused(); }), "bringing it to the front does it too");
    settle();

    const float size = whole(style::titlebar::button_size), gap = whole((style::titlebar::height - size) * 0.5f);
    const t_vec2 close_button(rect.max.x - gap - size * 0.5f, rect.min.y + gap + size * 0.5f);
    shown = draw_outside;
    told = 0;
    settle();
    click(close_button);
    report(run([] { return told == 1; }) && platform::poll() && shows(), "a window that has something to lose stays open, and hears that the user wants to close it");
#ifdef _WIN32
    PostMessageW((HWND)platform::native_window(), WM_CLOSE, 0, 0);
    report(run([] { return told == 2; }) && SendMessageW((HWND)platform::native_window(), WM_QUERYENDSESSION, 0, 0) == FALSE && run([] { return told == 3; }), "also from the taskbar, or when windows shuts down");
#else
    XEvent closes = {};
    closes.xclient.type = ClientMessage;
    closes.xclient.window = (Window)platform::native_window();
    closes.xclient.message_type = XInternAtom(display, "WM_PROTOCOLS", False);
    closes.xclient.format = 32;
    closes.xclient.data.l[0] = (long)XInternAtom(display, "WM_DELETE_WINDOW", False);
    XSendEvent(display, closes.xclient.window, False, NoEventMask, &closes);
    XFlush(display);
    report(run([] { return told == 2; }), "also from the taskbar");
#endif

    has_icon = true;
    const bool there = run(platform::has_tray);
#ifdef _WIN32
    report(true, there ? "there's an icon next to the clock" : "there's no place for an icon next to the clock here");
#else
    report(there, "there's an icon next to the clock");
#endif
    if (there) {
        click(close_button);
        report(run([] { return !shows(); }) && platform::hidden() && platform::poll(), "with that one the window's button only hides it");
#ifdef _WIN32
        report(SendMessageW((HWND)platform::native_window(), WM_QUERYENDSESSION, 0, 0) == TRUE, "but windows can shut down");
#endif
        platform::show();
        run([] { return shows() && input::focused(); });
    }
    has_icon = false;
    report(run([] { return !platform::has_tray(); }), "it's gone when nobody asks for it anymore");
    shown = draw;
    settle();
}

static std::string wants; // keys
static int times = 0;     // they were pressed
static bool work = false; // nobody else has them

static void draw_keys() {
    draw();
    const platform::t_hotkey keys = platform::hotkey(wants, "Come to the front");
    work = keys.works;
    if (keys) {
        times++;
        platform::focus();
    }
    if (const platform::t_hotkey note = platform::hotkey("F9", "Another window"))
        windows::open("A note", t_vec2(300.f, 200.f), [] {}, { .pos = t_vec2(500.f, 300.f), .apart = true });
}

#ifdef _WIN32
static void press_keys(std::initializer_list<BYTE> keys) {
    for (auto it = keys.begin(); it != keys.end(); ++it)
        keybd_event(*it, 0, 0, 0);
    for (auto it = std::rbegin(keys); it != std::rend(keys); ++it)
        keybd_event(*it, 0, KEYEVENTF_KEYUP, 0);
    settle();
}
#endif

struct t_elsewhere { // another program's window, in the corner of the screen
#ifdef _WIN32
    const HWND window = red_window(20, 20, 300, 200);
    ~t_elsewhere() { DestroyWindow(window); }
    bool go() const {
        SetForegroundWindow(window);
        return run([] { return !input::focused(); });
    }
#else
    t_own_display program;
    Window window;
    t_elsewhere() {
        window = XCreateSimpleWindow(program.display, DefaultRootWindow(program.display), 20, 20, 300, 200, 0, 0, 0xFF0000);
        XSelectInput(program.display, window, KeyPressMask);
        XMapRaised(program.display, window);
        XSync(program.display, False);
    }
    bool go() const {
        click(t_vec2(100.f, 100.f));
        return run([this] {
            XSetInputFocus(program.display, window, RevertToPointerRoot, CurrentTime); // when there's no window manager
            XSync(program.display, False);
            return !input::focused();
        });
    }
#endif
    static void come_back(const t_rect& rect) { // like the user does, a window manager can refuse when nobody clicked. a click isn't enough without one
        click(rect.center());
        platform::focus();
        run([] { return input::focused(); });
    }
};

static void keys_from_elsewhere(const t_rect& rect) { // while another program is in front
    platform::set_window_rect(rect);
    shown = draw_keys;
    wants = "Ctrl+Alt+K";
    times = 0;
    settle();
    const t_elsewhere elsewhere;
    const auto go_away = [&] { return elsewhere.go(); };
#ifdef _WIN32
    const auto press = [] { press_keys({ VK_CONTROL, VK_MENU, 'K' }); };
    const auto others = [](bool have) { return have ? RegisterHotKey(nullptr, 1, MOD_CONTROL | MOD_ALT, 'M') : UnregisterHotKey(nullptr, 1); };
#else
    Display* const their_display = elsewhere.program.display;
    const auto press = [] { key("ctrl+alt+k"); settle(); };
    const auto others = [&](bool have) {
        const int code = XKeysymToKeycode(their_display, 'm');
        have ? XGrabKey(their_display, code, ControlMask | Mod1Mask, DefaultRootWindow(their_display), False, GrabModeAsync, GrabModeAsync) : XUngrabKey(their_display, code, ControlMask | Mod1Mask, DefaultRootWindow(their_display));
        return XSync(their_display, False) != 0;
    };
#endif
    report(go_away() && work, "another program is in front");
    press();
    report(run([] { return times == 1 && input::focused(); }), "keys that are pressed there arrive, and the window comes to the front");
    press();
    report(run([] { return times == 2; }), "they do in the window too");
#ifndef _WIN32
    go_away();
    key("Num_Lock");
    key("Caps_Lock");
    press();
    key("Num_Lock");
    key("Caps_Lock");
    report(run([] { return times == 3 && input::focused(); }), "also with num lock and caps lock on");
    go_away();
    if (std::system("xdotool keydown ctrl keydown alt keydown k sleep 1.2 keyup k keyup alt keyup ctrl"))
        printf("xdotool didn't work\n");
    settle();
    report(times == 4, "held they're pressed once");
#endif

    others(true);
    wants = "Ctrl+Alt+M";
    report(run([] { return !work; }), "it's known when another program has them");
    others(false);
    go_away();
    elsewhere.come_back(rect);
    report(run([] { return input::focused() && work; }), "they work once that one is gone and the user is back");
    go_away();
    const int before = times;
    press();
    report(times == before && !input::focused(), "keys that aren't asked for anymore are the others' again");

#ifndef _WIN32
    int least, most, each; // the keyboard has another layout, where z and k are the other way round
    XDisplayKeycodes(their_display, &least, &most);
    const KeyCode k = XKeysymToKeycode(their_display, 'k'), z = XKeysymToKeycode(their_display, 'z');
    KeySym* const on_k = XGetKeyboardMapping(their_display, k, 1, &each), * const on_z = XGetKeyboardMapping(their_display, z, 1, &each);
    const auto swap = [&](bool now) {
        XChangeKeyboardMapping(their_display, k, each, now ? on_z : on_k, 1);
        XChangeKeyboardMapping(their_display, z, each, now ? on_k : on_z, 1);
        XSync(their_display, False);
        settle();
    };
    wants = "Ctrl+Alt+K";
    settle();
    swap(true);
    if (std::system(("xdotool key ctrl+alt+" + std::to_string(z)).c_str()))
        printf("xdotool didn't work\n");
    const bool follows = run([&] { return times == before + 1 && input::focused(); });
    go_away();
    swap(false);
    press();
    report(follows && run([&] { return times == before + 2 && input::focused(); }), "a letter is on the key that types it, also after going to another layout");
    XFree(on_k);
    XFree(on_z);
#endif

    go_away();
#ifdef _WIN32
    press_keys({ VK_F9 });
#else
    key("F9");
#endif
    const auto in_it = [] {
        bool out = false;
        windows::each([&out] { out |= windows::name() == "A note" && input::focused(); });
        return out;
    };
    report(run(in_it) && !input::focused(), "another window can open for them, in front");
    windows::close("A note");
    shown = draw;
    settle();
    elsewhere.come_back(rect);
}

static std::vector<std::string> given_to_it; // what it was started with
static int started_times = 0;

static void draw_started() {
    draw();
    for (const std::string& argument : platform::started_with())
        given_to_it.push_back(argument);
    started_times += platform::started_again();
}

#ifdef _WIN32
static std::wstring this_program(const std::wstring& arguments) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return L"\"" + std::wstring(path) + L"\" " + arguments;
}

static HANDLE start(std::wstring command) { // null when it couldn't be
    STARTUPINFOW how = { sizeof(how) };
    PROCESS_INFORMATION what = {};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &what))
        return nullptr;
    CloseHandle(what.hThread);
    return what.hProcess;
}

static bool clicked = false;
static int desktop_with_icon() { // --desktop, another program that starts this one with a click on its window. windows wants to see that before one of the app's comes to the front
    WNDCLASSW red = {};
    red.lpfnWndProc = [](HWND window, UINT message, WPARAM w, LPARAM l) {
        clicked |= message == WM_LBUTTONDOWN;
        return DefWindowProcW(window, message, w, l);
    };
    red.hInstance = GetModuleHandleW(nullptr);
    red.hbrBackground = CreateSolidBrush(RGB(255, 0, 0));
    red.lpszClassName = L"desktop with an icon";
    RegisterClassW(&red);
    const HWND window = CreateWindowExW(WS_EX_TOPMOST, red.lpszClassName, red.lpszClassName, WS_POPUP | WS_VISIBLE, 20, 20, 300, 200, nullptr, nullptr, red.hInstance, nullptr);
    SetForegroundWindow(window);
    const ULONGLONG begun = GetTickCount64();
    while (!clicked && GetTickCount64() - begun < 20000) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);)
            DispatchMessageW(&message);
    }
    DWORD code = 4;
    if (const HANDLE second = clicked ? start(this_program(L"--again \"a pict\xFCre.png\" word")) : nullptr) {
        WaitForSingleObject(second, 10000);
        GetExitCodeProcess(second, &code);
        CloseHandle(second);
    }
    return (int)code;
}
#endif

static int start_itself(const std::string& arguments) { // and wait for it, what it returned
#ifdef _WIN32
    DWORD code = 100;
    const HANDLE program = start(this_program(path_of(arguments).wstring()));
    run([program] { return !program || WaitForSingleObject(program, 0) == WAIT_OBJECT_0; }, 20.f);
    GetExitCodeProcess(program, &code);
    CloseHandle(program);
    return (int)code;
#else
    const int status = std::system(("'" + std::filesystem::read_symlink("/proc/self/exe").string() + "' " + arguments).c_str());
    return WIFEXITED(status) ? WEXITSTATUS(status) : 100;
#endif
}

static int places_of_app(const std::string& folder, int start) { // --places, an app of its own that's started a few times
    platform::portable_folder = folder;
    platform::app_id = "celosui.places";
    platform::resizable = true;
    windows::keep_places();
    if (!platform::create("CelosUI places", t_vec2(60.f, 60.f), t_vec2(420.f, 320.f)))
        return 77;
    initialize::fonts();
    const t_rect place(200.f, 150.f, 733.f, 501.f), other(260.f, 210.f, 621.f, 480.f), last(90.f, 80.f, 590.f, 480.f);
    windows::open("Another", t_vec2(300.f, 200.f), draw, { .resizable = true, .apart = true });
    run([] { return windows::state("Another") != nullptr; });
    settle();
    const auto of_other = [](const std::function<void()>& f) {
        const ui::meanwhile in(windows::state("Another"));
        f();
    };
    const auto at_place = [&](const t_rect& where) { return run([&] { return is(platform::window_normal) && close_to(platform::window_rect(), where) && close_to(ui::size, where.size()); }); };
    const auto other_there = [&] {
        t_rect there;
        return run([&] {
            of_other([&] { there = platform::window_rect(); });
            return close_to(there, other);
        });
    };
    switch (start) {
    case 1:
        report(close_to(ui::size, t_vec2(420.f, 320.f) * style::scale), "the first time an app starts its window is as large as it says");
        platform::set_window_rect(place);
        of_other([&] { platform::set_window_rect(other); });
        report(at_place(place) && other_there(), "both windows go somewhere else");
        break;
    case 2:
        report(at_place(place), "the next time it's there again");
        report(other_there(), "another window of the app too");
        platform::focus(); // the other one is above it, and wine loses track of one that's maximized from below
        run([] { return input::focused(); });
        settle();
        platform::maximize();
        report(run([] { return is(platform::window_maximized); }), "it's maximized");
        break;
    case 3:
        report(run([] { return is(platform::window_maximized); }), "and is again the next time");
        platform::restore();
        report(at_place(place), "but it goes back to where it was before");
        platform::hide();
        run([] { return !shows(); });
        break;
    case 4:
        report(at_place(place), "one that was hidden when the app ended shows where it was");
        platform::set_window_rect(last);
        report(at_place(last), "it's moved again");
#ifdef _WIN32
        SendMessageW((HWND)platform::native_window(), WM_ENDSESSION, TRUE, 0); // windows ends the app after that
        TerminateProcess(GetCurrentProcess(), broken ? 1 : 137);
#else
        run([] { return false; }, 1.5f);
        if (!broken)
            raise(SIGKILL);
#endif
        break;
    case 5:
        report(at_place(last), "and it's there after the app was killed");
        break;
    default: // the screen it was on isn't there anymore
        report(platform::screen_at(t_vec2()).all.contains(platform::window_rect()) && close_to(ui::size, t_vec2(400.f, 300.f) * style::scale), "one that was on a screen that's gone is on another one");
    }
    platform::destroy();
    initialize::destroy();
    return broken;
}

static void whole_window() {
    draw();
    static int frames = 0;
    const t_rect at = platform::window_rect();
    const bool there = close_to(at.center(), platform::screen_at(at.center()).work.center()) && close_to(ui::size, t_vec2(420.f, 320.f) * style::scale);
    if (!there && ++frames < 100)
        return;
    report(there, "it opens in the middle of the screen");
#ifndef _WIN32
    Display* const own = XOpenDisplay(nullptr);
    Atom type;
    int format;
    unsigned long count = 0, left;
    unsigned char* size = nullptr;
    XGetWindowProperty(own, (Window)platform::native_window(), XInternAtom(own, "_NET_WM_ICON", False), 0, 2, False, XA_CARDINAL, &type, &format, &count, &left, &size);
    report(count == 2 && ((const unsigned long*)size)[0] == 64 && ((const unsigned long*)size)[1] == 64, "with the icon that's compiled in");
    if (size)
        XFree(size);
    XCloseDisplay(own);
#endif
    platform::close();
}

static int whole_app() { // --whole, one that's nothing but ui::run()
    platform::app_id = "celosui.whole";
    ui::size = t_vec2(420.f, 320.f);
    const std::vector<unsigned char> icon = resources::images::png(std::vector<unsigned char>(64 * 64 * 4, 255), 64, 64);
    platform::icon_png = icon;
    const int ended = ui::run("CelosUI whole", whole_window);
    return ended ? ended : broken;
}

#ifndef _WIN32
static int driverless_app() { // --driverless, one that can't open its window
    setenv("VK_DRIVER_FILES", "/nowhere", 1);
    setenv("VK_ICD_FILENAMES", "/nowhere", 1); // older ones look there
    platform::app_name = "Notes & more";
    platform::app_id = "celosui.driverless";
    if (ui::run("All notes", draw) != 1)
        return 2;
    const std::string all = "Notify(\"Notes & more\" 0 \"celosui.driverless\" \"All notes\" \"" + std::string(platform::no_window) + "\" [] [urgency=2] 0)";
    if (!reader->asks(all))
        printf("         asked for: %s\n", reader->asked_for.c_str());
    return !reader->asks(all);
}
#endif

static void places(const t_rect& rect) {
    namespace fs = std::filesystem;
    platform::set_window_rect(rect);
    settle();
    const fs::path folder = fs::temp_directory_path() / ("celosui places " + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto starts = [&](int start, int ends = 0) { return start_itself("--places \"" + tidy(folder) + "\" " + std::to_string(start)) == ends; };
    report(starts(1) && starts(2) && starts(3) && starts(4, 137) && starts(5), "windows are where they were when the app ended"); // the fourth is killed
    std::ofstream(folder / "windows.txt") << "(first) = 90000 90000 400 300\n";
    report(starts(6), "also when that's nowhere now");
    fs::remove_all(folder);
}

static void started_again(const t_rect& rect) { // while another program is in front
    namespace fs = std::filesystem;
    platform::set_window_rect(rect);
    shown = draw_started;
    settle();
    given_to_it.clear();
    const fs::path folder = fs::temp_directory_path() / ("celosui starts " + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())), before = fs::current_path();
    const std::string file = tidy(folder / path_of("a pict\xC3\xBCre.png"));
    fs::create_directories(folder);
    std::ofstream(path_of(file)) << "a picture";
    fs::current_path(folder);
    report(!platform::runs_already(), "the first one is alone");
#ifdef _WIN32
    const auto start_again = [] {
        const HANDLE desktop = start(this_program(L"--desktop"));
        run([] { return !input::focused(); }, 5.f);
        run([] { return false; }, 0.3f);
        const bool away = !input::focused();
        click(t_vec2(100.f, 100.f));
        DWORD code = 5;
        run([desktop] { return WaitForSingleObject(desktop, 0) == WAIT_OBJECT_0; }, 10.f);
        GetExitCodeProcess(desktop, &code);
        CloseHandle(desktop);
        return away && code == 0;
    };
    const std::vector<std::string> all = { "--again", file, "word" };
#else
    const t_elsewhere elsewhere;
    const std::string command = "'" + fs::read_symlink("/proc/self/exe").string() + "' --again 'a pict\xC3\xBCre.png' word '" + platform::address_of(file) + "'";
    const auto start_again = [&] { return elsewhere.go() && std::system(command.c_str()) == 0; };
    const std::vector<std::string> all = { "--again", file, "word", file };
#endif
    report(start_again() && run([] { return input::focused(); }), "started again it comes to the front, and the second one ends");
    report(run([&] { return given_to_it == all; }) && started_times == 1, "with what that one was started with, files by their whole path");
    platform::hide();
    run([] { return !shows(); });
    report(start_again() && run([] { return shows() && input::focused(); }) && started_times == 2, "a hidden one is there again");
    fs::current_path(before);
    fs::remove_all(folder);
    shown = draw;
    settle();
}

#ifndef _WIN32
static void keys_in_wayland(const t_rect& rect) { // x11 only hears of those in its own windows there, so the desktop is asked
    platform::set_window_rect(rect);
    setenv("WAYLAND_DISPLAY", "nobody-is-there", 1);
    reader->has_keys = true;
    wants = "Ctrl+Alt+K";
    times = 0;
    shown = draw_keys;
    const auto given = [](const std::string& all) {
        const bool ok = run([&] { return reader->keys() == all; }) && !reader->broken_session;
        if (!ok)
            printf("         it gave away: %s\n", reader->keys().c_str());
        return ok;
    };
    report(given("CTRL+ALT+k (Come to the front), F9 (Another window)") && run([] { return work; }), "in a wayland session the desktop is asked for them");
    report(reader->app() == platform::app_id, "it knows who asks, before it's asked for anything");
    platform::minimize();
    run([] { return ui::display_size.x == 0.f; });
    key("ctrl+alt+k");
    settle();
    const bool quiet = times == 0;
    reader->press_keys("CTRL+ALT+k");
    report(quiet && run([] { return times == 1 && input::focused() && ui::display_size.x > 0.f; }), "it says when they're pressed");
    wants = "Ctrl+Alt+?";
    report(given("CTRL+ALT+SHIFT+slash (Come to the front), F9 (Another window)") && run([] { return work; }), "it hears when the app wants others");
    reader->refuses = "SHIFT+Page_Up";
    wants = "Shift+Page Up";
    const bool other_name = run([] { return reader->keys() == "F9 (Another window), SHIFT+Prior (Come to the front)"; }); // x11 has two for it
    reader->refuses = "LOGO+KP_5";
    wants = "Super+Num 5";
    report(other_name && given("F9 (Another window), LOGO+KP_5 (Come to the front)") && run([] { return !work; }), "the user may not want some");
    reader->refuses.clear();
    reader->change_keys({ "LOGO+KP_5" });
    const bool now = run([] { return work; });
    reader->change_keys({ "F9" });
    report(now && run([] { return !work; }), "or change them later");
    const int before = times;
    reader->change("org.freedesktop.portal.Desktop", false);
    settle();
    reader->change("org.freedesktop.portal.Desktop", true);
    report(run([] { return work; }) && !reader->broken_session && reader->app() == platform::app_id, "it's asked again after it was gone");
    reader->press_keys("LOGO+KP_5");
    report(run([&] { return times == before + 1; }), "and they work again");

    shown = draw;
    report(given(""), "they're given back when nobody asks for them anymore");
    reader->has_keys = false;
    shown = draw_keys;
    wants = "Ctrl+Alt+K";
    platform::focus();
    run([] { return input::focused(); });
    settle();
    key("ctrl+alt+k");
    report(run([&] { return times == before + 2; }) && !work, "where it has none to give away x11's have to do");
    unsetenv("WAYLAND_DISPLAY");
    shown = draw;
    settle();
}
#endif

static void notices(const t_rect& rect) {
    platform::set_window_rect(rect);
    settle();
    const auto answered = [](const char* name, int button) { return run([&] { return platform::answered(name) == button; }); };
#ifdef _WIN32
    platform::notify("build", { .title = "The build <failed>", .text = "3 & 4 are red\nand the rest isn't", .buttons = { "Show them", "Try again" }, .urgent = true });
    platform::notify("mail", { .title = "Ada" });
    run([] { return false; }, 2.f);
    platform::notify("build", { .title = "It's built", .silent = true });
    run([] { return false; }, 1.f);
    platform::take_back("build");
    platform::take_back("mail");
    report(!run([] { return platform::answered("build") != -1 || platform::answered("mail") != -1; }, 0.5f), "notifications come and go");
    (void)answered;
#else
    const auto asks = [](const std::string& what) {
        const bool ok = run([&] { return reader->asks(what); });
        if (!ok)
            printf("         asked for: %s\n", reader->asked_for.c_str());
        return ok;
    };
    const std::string app = "Notify(\"CelosUI window checks\" ", desktop = "desktop-entry=\"celosui.checks\"", icon = desktop + ", image-data=(64 64 256 1 8 4 \"\")";
    platform::notify("build", { .title = "The build <failed>", .text = "3 & 4 are red", .buttons = { "Show them", "Try again" }, .picture = "/tmp/a picture.png", .urgent = true });
    report(asks(app + "0 \"\" \"The build <failed>\" \"3 &amp; 4 are red\" [\"default\", \"Open\", \"0\", \"Show them\", \"1\", \"Try again\"] [urgency=2, " + desktop + ", image-path=\"file:///tmp/a%20picture.png\"] 0)"), "the desktop is asked to show a notification");
    platform::minimize();
    run([] { return ui::display_size.x == 0.f; });
    reader->click_notice("1");
    report(answered("build", 1) && !run([] { return ui::display_size.x > 0.f; }, 0.3f), "a button of it arrives, and leaves the window alone");
    platform::notify("build", { .title = "It's built", .silent = true });
    report(asks(app + "0 \"\" \"It's built\" \"\" [\"default\", \"Open\"] [urgency=1, suppress-sound=1, " + icon + "] -1)"), "the next one is a new one after that");
    reader->click_notice("default");
    report(answered("build", platform::the_notice) && run([] { return ui::display_size.x > 0.f && input::focused(); }), "a click on the rest of it brings the window to the front");

    platform::notify("mail", { .title = "Ada" });
    const bool first = asks(app + "0 \"\" \"Ada\" \"\" [\"default\", \"Open\"] [urgency=1, " + icon + "] -1)");
    settle();
    platform::notify("mail", { .title = "Ada and Grace" });
    report(first && asks(app + "9 \"\" \"Ada and Grace\" \"\" [\"default\", \"Open\"] [urgency=1, " + icon + "] -1)"), "one that's there changes");
    platform::take_back("mail");
    report(asks("CloseNotification(9)"), "and can be taken back");
    platform::notify("mail", { .title = "Alan" });
    asks(app + "0 \"\" \"Alan\" \"\" [\"default\", \"Open\"] [urgency=1, " + icon + "] -1)");
    reader->close_notice();
    report(run([] { return platform::notice_of("mail")->over.load(); }) && platform::answered("mail") == -1, "one that the user closes isn't clicked");

    reader->plain_notices = true;
    reader->change("org.freedesktop.Notifications", true);
    settle();
    platform::notify("mail", { .title = "Ada", .text = "3 < 4", .buttons = { "Read" } });
    report(asks(app + "0 \"\" \"Ada\" \"3 < 4\" [] [urgency=1, " + icon + "] -1)"), "somebody else who shows them may know less");
    reader->has_notices = false;
    reader->change("org.freedesktop.Notifications", false);
    settle();
    platform::notify("mail", { .title = "Nobody is there" });
    report(run([] { return platform::notice_of("mail")->over.load(); }), "with nobody the window shows it");
    reader->has_notices = true;
    reader->plain_notices = false;
    reader->change("org.freedesktop.Notifications", true);
    settle();
    platform::notify("mail", { .title = "The last one" });
    platform::end_parts(); // destroy() does it first
    report(reader->asks(app + "0 \"\" \"The last one\" \"\" [\"default\", \"Open\"] [urgency=1, " + icon + "] -1)"), "one from right before the app ends still shows");
#endif
}

#ifndef _WIN32
static void icon_in_panel(const t_rect& rect) { // the one of the tests' desktop
    platform::set_window_rect(rect);
    settle();
    const auto is = [](const std::string& what, const std::string& should) {
        if (what != should)
            printf("         it's %s\n", what.c_str());
        return what == should;
    };
    has_icon = true, paused = false;
    shown = draw_outside;
    report(run(platform::has_tray) && reader->asks("RegisterStatusNotifierItem(\"/StatusNotifierItem\")"), "the panel gets an icon");
    const std::string empty = "\"\"";
    report(is(reader->icon_is("ToolTip"), "(\"\" [] \"Runs\" \"\")") && is(reader->icon_is("Id"), "\"celosui.checks\"") && is(reader->icon_is("Title"), "\"CelosUI window checks\"") && is(reader->icon_is("Menu"), "\"/StatusNotifierItem/menu\"")
        && is(reader->icon_is("Nothing"), "org.freedesktop.DBus.Error.InvalidArgs"), "with what the app says about it");
    const std::string sizes = reader->icon_is("IconPixmap");
    report(sizes.starts_with("[(16 16 ") && sizes.find("(22 22 ") != std::string::npos && sizes.find("(64 64 ") != std::string::npos, "in the sizes that panels have");
    const std::string menu = reader->menu();
    std::vector<int> numbers; // of the ones in it
    for (size_t at = menu.find('('); at != std::string::npos; at = menu.find('(', at + 1))
        numbers.push_back(atoi(menu.c_str() + at + 1));
    report(numbers.size() == 6 && numbers[0] == 0 && is(menu.substr(menu.find('(')), "(0 [children-display=\"submenu\"] [(" + std::to_string(numbers.size() > 1 ? numbers[1] : 0) + " [label=\"__Pause\", enabled=1, shortcut=[[\"Control\", \"P\"]]] []), ("
        + std::to_string(numbers.size() > 2 ? numbers[2] : 0) + " [children-display=\"submenu\", label=\"More\", enabled=1] [(" + std::to_string(numbers.size() > 3 ? numbers[3] : 0) + " [label=\"The end\", enabled=1] [])]), ("
        + std::to_string(numbers.size() > 4 ? numbers[4] : 0) + " [type=\"separator\"] []), (" + std::to_string(numbers.size() > 5 ? numbers[5] : 0) + " [label=\"Never\", enabled=0] [])])"), "and its menu");
    if (numbers.size() != 6)
        numbers.resize(6);
    report(reader->menu(0, 1).find("The end") == std::string::npos && reader->menu(numbers[2]).find("The end") != std::string::npos && is(reader->menu(1), "org.freedesktop.DBus.Error.InvalidArgs"), "all of it or only a part");

    reader->news();
    seen.clear();
    reader->pick_in_menu(numbers[1]);
    std::string news;
    report(run([] { return paused; }) && run([&] { news += reader->news(); return news == "NewToolTip LayoutUpdated "; }) && is(reader->icon_is("ToolTip"), "(\"\" [] \"Paused\" \"\")") && reader->menu().find("toggle-type=\"checkmark\", toggle-state=1") != std::string::npos,
        "what's picked happens, and the panel hears what changed");
    reader->pick_in_menu(numbers[3]);
    reader->pick_in_menu(numbers[5]);
    settle();
    report(is(seen, "pause the end "), "in a menu in it too, but not what can't be picked");
    platform::hide();
    run([] { return !shows(); });
    reader->click_icon();
    report(run([] { return shows() && input::focused(); }) && is(seen, "pause the end click "), "a click brings a hidden window back");

    reader->has_panel = false;
    reader->change("org.kde.StatusNotifierWatcher", false);
    report(run([] { return !platform::has_tray(); }), "the app knows when there's no panel anymore");
    reader->has_panel = true;
    reader->change("org.kde.StatusNotifierWatcher", true);
    report(run(platform::has_tray), "and it's in the next one");
    has_icon = false;
    report(run([] { return !reader->has_icon(); }) && !platform::has_tray(), "until it isn't asked for anymore");
    shown = draw;
    settle();
}

static void icon_in_small_panel(const t_rect& rect) { // one that only has room for a window of the app's
    if (XGetSelectionOwner(display, XInternAtom(display, "_NET_SYSTEM_TRAY_S0", False)) != None) { // it wouldn't get it back
        printf("skipped  the icon in a small panel, there's a real one\n");
        return;
    }
    platform::set_window_rect(rect);
    settle();
    const auto works = [](const std::string& command) {
        if (std::system(("xdotool " + command).c_str()))
            printf("xdotool didn't work\n");
    };
    const auto keys = [&](std::initializer_list<const char*> all) {
        for (const char* const key : all) {
            works(std::string("key ") + key);
            settle();
        }
    };
    const auto holds = [] { // the menu has the keyboard, wherever it was
        const bool taken = XGrabKeyboard(display, DefaultRootWindow(display), False, GrabModeAsync, GrabModeAsync, CurrentTime) == AlreadyGrabbed;
        if (!taken)
            XUngrabKeyboard(display, CurrentTime);
        XSync(display, False);
        return taken;
    };
    const auto covers = [] { // the size of what the menu's window has on the screen
        Window root, parent, * all = nullptr;
        unsigned int count = 0;
        t_vec2 size;
        XQueryTree(display, DefaultRootWindow(display), &root, &parent, &all, &count);
        for (unsigned int i = 0; i < count; i++)
            if (const std::vector<long> kind = property<long>(all[i], "_NET_WM_WINDOW_TYPE"); !kind.empty() && (Atom)kind[0] == XInternAtom(display, "_NET_WM_WINDOW_TYPE_POPUP_MENU", False)) {
                int bounded, clipped, x, y, clip_x, clip_y;
                unsigned int width, height, clip_width, clip_height;
                XShapeQueryExtents(display, all[i], &bounded, &x, &y, &width, &height, &clipped, &clip_x, &clip_y, &clip_width, &clip_height);
                size = t_vec2((float)width, (float)height);
            }
        if (all)
            XFree(all);
        return size;
    };
    const auto open = [] { return windows::is_open("##menu of the tray"); };
    const auto change = [](bool comes) {
        reader->has_panel = comes;
        reader->change("org.kde.StatusNotifierWatcher", comes);
    };
    static const platform::t_icon half = [] {
        platform::t_icon green(std::vector<unsigned char>(64 * 64 * 4), 64, 64);
        for (size_t i = 0; i < green.rgba.size(); i += 4)
            green.rgba[i + 1] = 255, green.rgba[i + 3] = 128;
        return green;
    }();
    change(false);
    own_icon = &half, has_icon = true, paused = false;
    seen.clear();
    shown = draw_outside;
    settle();
    const bool alone = !platform::has_tray();
    auto panel = std::make_unique<t_small_panel>();
    const auto looks = [&](unsigned long color) {
        const bool ok = run([&] { return panel->middle() == color; });
        if (!ok)
            printf("         it's %lx\n", panel->middle());
        return ok;
    };
    report(alone && run(platform::has_tray) && looks(0x00807F), "a small panel gets an icon the older way, once it's there");
    move_mouse(t_small_panel::place().center());
    report(run([] { return windows::is_open("##tip of the tray"); }), "when the mouse rests on it there's its tip");
    works("click 3");
    const bool opens = run([&] { return open() && holds(); });
    settle();
    const t_vec2 size = covers();
    report(opens && !windows::is_open("##tip of the tray") && size.x > 50.f && size.x < 400.f && size.y > 50.f && size.y < 300.f, "a right click opens its menu, there's nothing around it");
    keys({ "Down", "Return" });
    report(run([] { return paused; }) && run([&] { return !open(); }) && !holds(), "it's used with the keyboard");
    works("click 3");
    run([&] { return open() && holds(); });
    settle();
    keys({ "Down", "Down", "Right", "Return" });
    report(run([] { return seen == "pause the end "; }) && run([&] { return !open(); }), "and has others in it");
    works("click 3");
    run([&] { return open() && holds(); });
    settle();
    const float gap = whole((style::titlebar::height - style::titlebar::button_size) * 0.5f) + style::titlebar::button_size * 0.5f;
    click(t_vec2(rect.max.x - gap, rect.min.y + gap)); // that hides the window
    report(run([&] { return !open(); }) && !run(platform::hidden, 0.3f) && seen == "pause the end ", "a click anywhere else only closes it");
    platform::hide();
    run([] { return !shows(); });
    click(t_small_panel::place().center());
    report(run([] { return shows() && input::focused(); }) && seen == "pause the end click ", "a click brings a hidden window back");

    panel.reset();
    report(run([] { return !platform::has_tray(); }), "it's gone along with the panel");
    panel = std::make_unique<t_small_panel>(true);
    report(run(platform::has_tray) && looks(0x80008000), "the next one has it see-through");
    panel->throws_out = true;
    panel.reset();
    const bool out = run([] { return !platform::has_tray(); });
    panel = std::make_unique<t_small_panel>();
    report(out && run(platform::has_tray), "a panel may also throw it out before it ends");
    change(true);
    const bool moved = run([&] { return reader->has_icon() && panel->icon == None; }) && platform::has_tray();
    change(false);
    report(moved && run([&] { return panel->icon != None; }) && run(platform::has_tray), "one that asks the app about it is better, as long as there is one");
    has_icon = false;
    report(run([&] { return panel->icon == None; }) && !platform::has_tray(), "until it isn't asked for anymore");
    change(true);
    own_icon = nullptr;
    shown = draw;
    settle();
}
#endif

int main(int argc, char** argv) {
    const std::string_view what = argc > 1 ? argv[1] : "";
    platform::app_id = "celosui.checks";
    if (what == "--again") // see started_again()
        return platform::runs_already() ? 0 : 3;
#ifdef _WIN32
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (what == "--desktop")
        return desktop_with_icon();
#else
    t_input_method types;
    method = &types;
    t_desktop reads;
    reader = &reads;
#endif
    if (what == "--places")
        return places_of_app(argv[2], atoi(argv[3]));
    if (what == "--whole")
        return whole_app();
#ifndef _WIN32
    if (what == "--driverless")
        return driverless_app();
#endif
    platform::resizable = true;
    int messages = 0;
    platform::on_message = [&](unsigned int, uintptr_t, intptr_t, intptr_t&) { messages++; return false; };
    platform::set_icon({ std::vector<unsigned char>(64 * 64 * 4), 64, 64 }); // one that nobody sees
    if (!platform::create("CelosUI window checks", t_vec2(100.f, 100.f), t_vec2(500.f, 400.f))) {
        printf("there's no window to check, skipped\n");
        return 77;
    }
    initialize::fonts();
    const bool hidden = !shows() && platform::poll() && !shows();
    ui::render(draw_square);
    const bool shown_then = shows();
    const auto square = [] { return (on_screen(platform::window_rect().min + t_vec2(150.f, 150.f)) & 0xFFFFFF) == rgba(0, 255, 0, 0); };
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
    report(run([] { return close_to(platform::window_rect().size(), t_vec2(600.f, 450.f)); }) && is(platform::window_normal), "changing ui::size resizes the window");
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
            most = larger(most, platform::frame_stats.drawn_pixels);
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
    const int percent = (int)(100.f * most / rect.width() / rect.height());
    report(different == 0 && percent < 20, "drawn only where it changed, " + std::to_string(percent) + "% of it at most, the screen shows the same as drawn as a whole");
    if (different)
        printf("         %d pixels are different\n", different);
    shown = draw;
    settle();

    platform::maximize();
    report(run([&] { return is(platform::window_maximized) && ui::size.x > rect.width() && ui::size.y > rect.height(); }), "it's maximized");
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
    report(close_to(ui::size, rect.size()), "but the ui keeps its own");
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
    report(run([&] { return close_to(platform::window_rect().size(), rect.size() * 1.25f); }), "it follows the scale");
    style::set_scale(scale);
    report(run([&] { return close_to(platform::window_rect().size(), rect.size()); }), "both ways");
    style::set_scale(scale * 0.5f);
    report(run([&] { return close_to(platform::window_rect().size(), rect.size() * 0.5f); }), "and to less than its smallest size was before");
    style::set_scale(scale);
    run([&] { return close_to(platform::window_rect().size(), rect.size()); });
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
        report(close_to(platform::window_rect(), goal) && close_to(ui::size, goal.size()), what);
        platform::set_window_rect(rect);
        settle();
    };
    for (const std::string also : { "", ", in a ui from the right too" }) {
        ui::right_to_left = !also.empty();
        pull(rect.min + t_vec2(200.f, 20.f), t_vec2(40.f, 60.f));
        report(!input::mouse_down(input::left) && !platform::key_held(keys::mouse_left), "the button is up again once the titlebar was let go of" + also);
        expect(t_rect(rect.min + t_vec2(40.f, 60.f), rect.max + t_vec2(40.f, 60.f)), "which moves it" + also);
        const t_vec2 out(-rect.min.x - 150.f, 40.f);
        pull(rect.min + t_vec2(200.f, 20.f), out);
        expect(t_rect(rect.min + out, rect.max + out), "past the edge of the screen too" + also);
        pull(t_vec2(rect.max.x - 2.f, rect.min.y + 200.f), t_vec2(80.f, 30.f));
        expect(t_rect(rect.min, rect.max + t_vec2(80.f, 0.f)), "the right edge makes it wider" + also);
        pull(rect.min + t_vec2(2.f, 2.f), t_vec2(-60.f, -40.f));
        expect(t_rect(rect.min - t_vec2(60.f, 40.f), rect.max), "the top left corner pulls both, the others stay" + also);
        pull(rect.max - t_vec2(2.f, 2.f), t_vec2(-300.f, -280.f));
        expect(t_rect(rect.min, rect.min + platform::min_size * style::scale), "not smaller than its smallest size" + also);
    }
    ui::right_to_left = false;
    for (const bool left : { false, true }) {
        report_fits(rect, left);
        platform::set_window_rect(rect);
        settle();
    }

    float furthest = 0.f;
    for (int i = 0; i < 4; i++) {
        mouse_to(rect.min + t_vec2(200.f, 20.f));
        flick();
        mouse_to(rect.min + t_vec2(350.f, 170.f));
        settle();
        const t_vec2 off = platform::window_rect().min - rect.min;
        furthest = larger(furthest, larger(fabsf(off.x), fabsf(off.y)));
    }
    report(furthest <= 12.f && platform::window_rect().size().x == rect.width(), "let go of right away it doesn't stick to the mouse");
    platform::set_window_rect(rect);
    settle();
    wheels(rect);

    mouse_to(rect.min + t_vec2(200.f, 20.f));
    for (int i = 0; i < 2; i++) {
        mouse_button(true);
        mouse_button(false);
    }
    report(run([] { return is(platform::window_maximized); }), "a double click on the titlebar maximizes it");
    settle();
    const t_vec2 held(maximized.min.x + maximized.width() * 0.5f, maximized.min.y + 20.f);
    pull(held, t_vec2(30.f, 100.f));
    const t_rect now = platform::window_rect();
    report(is(platform::window_normal) && close_to(now.size(), rect.size()) && fabsf(now.center().x - held.x - 30.f) <= 2.f && fabsf(now.min.y - maximized.min.y - 100.f) <= (ours ? 2.f : 12.f), "pulling it down brings its own size back, under the mouse");

    // held at the edge of the screen
    const platform::t_screen screen = platform::screen_at(rect.min);
    const t_vec2 center(whole(screen.work.center().x), whole(screen.work.center().y));
    if (!ours)
        printf("this window manager snaps windows its own way, that isn't checked\n");
    else {
        platform::set_window_rect(rect);
        settle();
#ifdef _WIN32
        const HWND behind = red_window((int)center.x, (int)screen.all.min.y, (int)(screen.all.max.x - center.x), (int)screen.all.height());
#endif
        shown = draw_square;
        settle();
        const style::t_look::t_snap& look = style::themes::active.snap;
        const t_vec2 corner = t_vec2(center.x, screen.work.min.y) + t_vec2(look.gap, look.gap) * style::scale; // of the preview, at the top left of the right half
        const t_vec2 border = corner + t_vec2(0.f, 60.f), inside = corner + t_vec2(60.f, 60.f);
        const t_rgba border_before = on_screen(border), inside_before = on_screen(inside);
        const auto tinted = [](t_rgba now, t_rgba before, const t_vec4& color, bool always = false) { // a compositor mixes them
            const t_vec4 under = t_color(before).value, is = t_color(now).value;
            const float amount = see_through ? color.w : always ? 1.f : 0.f;
            const auto close = [&](float is, float under, float color) { return fabsf(is - (under + (color - under) * amount)) < 0.02f; };
            return close(is.x, under.x, color.x) && close(is.y, under.y, color.y) && close(is.z, under.z, color.z);
        };
        const t_vec2 from = rect.min + t_vec2(200.f, 20.f);
        hold(from, t_vec2(screen.all.max.x - 1.f, screen.all.center().y) - from);
        const auto report_colors = [&](bool ok, const char* what) {
            report(ok, what);
            if (!ok)
                printf("         on the screen: %06x became %06x at its border, %06x became %06x inside\n", border_before, on_screen(border), inside_before, on_screen(inside));
        };
        report_colors(run([&] { return tinted(on_screen(border), border_before, look.border.get(), true) && tinted(on_screen(inside), inside_before, look.fill.get()); }), "held at the right edge a preview shows that half");
        report(on_screen(platform::window_rect().min + t_vec2(150.f, 150.f)) == rgba(0, 255, 0, 0), "under the window, not over it");
        mouse_to(screen.all.center());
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
            const t_vec2 from = rect.min + t_vec2(200.f, 20.f);
            pull(from, at - from);
            report(close_to(platform::window_rect(), goal) && close_to(ui::size, goal.size()), what);
        };
        drop(t_vec2(screen.all.max.x - 1.f, screen.all.center().y), t_rect(t_vec2(center.x, screen.work.min.y), screen.work.max), "dropped at the right edge it fills that half");
        drop(t_vec2(screen.all.min.x, screen.all.min.y + 5.f), t_rect(screen.work.min, center), "in the top left corner a quarter");
        drop(t_vec2(screen.all.min.x, screen.all.center().y), t_rect(screen.work.min, t_vec2(center.x, screen.work.max.y)), "at the left edge that half");
        pull(screen.work.min + t_vec2(200.f, 20.f), t_vec2(100.f, 100.f));
        report(close_to(platform::window_rect().size(), rect.size()), "pulled away it has its own size again");
        drop(t_vec2(screen.all.center().x, screen.all.min.y), maximized, "at the top it's maximized");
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
    click(rect.min + t_vec2(200.f, 20.f)); // it has the keyboard then
    windows_key(VK_UP);
    report(run([] { return is(platform::window_maximized); }) && close_to(platform::window_rect(), maximized), "win+up maximizes it");
    settle();
    windows_key(VK_DOWN);
    report(run([&] { return is(platform::window_normal) && close_to(platform::window_rect(), rect); }), "win+down brings it back");
    settle();
    windows_key(VK_LEFT);
    report(run([&] { return close_to(platform::window_rect(), t_rect(screen.work.min, t_vec2(center.x, screen.work.max.y))); }), "win+left snaps it to the left half");
    settle();
    keybd_event(VK_ESCAPE, 0, 0, 0); // windows may offer other windows for the other half
    keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
    settle();
    pull(platform::window_rect().min + t_vec2(200.f, 20.f), t_vec2(100.f, 100.f));
    report(close_to(platform::window_rect().size(), rect.size()), "and pulling it away gives it its own size");
    platform::set_window_rect(rect);
    settle();
#endif

    // the titlebar's buttons
    style::titlebar::buttons = true;
    const auto button = [](int from_right) {
        const float size = whole(style::titlebar::button_size), gap = whole((style::titlebar::height - size) * 0.5f);
        const t_rect now = platform::window_rect();
        return t_vec2(now.max.x - gap - size * 0.5f - from_right * (size + whole(gap * 0.5f)), now.min.y + gap + size * 0.5f);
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
        const t_vec2 wider = rect.size() + t_vec2(30.f, 20.f);
        XSendEvent(display, asks.xclient.window, False, NoEventMask, &asks);
        XResizeWindow(display, asks.xclient.window, (unsigned int)wider.x, (unsigned int)wider.y);
        XFlush(display);
        report(!counter.empty() && run([&] { return count() == next; }) && close_to(ui::size, wider), "a window manager that waits for a frame of the new size hears once it's on the screen");
    }
#endif

    links(rect);
    pictures_from_files(rect);
    going_away(rect);
    keys_from_elsewhere(rect);
    started_again(rect);
    report(start_itself("--whole") == 0, "ui::run() is a whole app");
#ifndef _WIN32
    report(start_itself("--driverless") == 0, "one that can't open its window says so in a notification");
#endif
    places(rect);
#ifndef _WIN32
    keys_in_wayland(rect);
#endif
    notices(rect);
#ifdef _WIN32
    typing(rect);
    files_to_pick(rect);
    given_files(rect);
#else
    input_methods(rect);
    files_to_pick(rect);
    files_elsewhere(rect);
    given_files(rect);
    selected_text(rect);
    icon_in_panel(rect);
    icon_in_small_panel(rect);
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
