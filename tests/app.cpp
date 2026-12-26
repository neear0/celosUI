#include <ui/ui.h>
#include <ui/testing/testing.h>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

using namespace celosia;
using testing::check;

// an app that's made with celosui_app(), see CMakeLists.txt: what the library knows of it before main() begins, and what's in the .exe.
// where it goes on linux is in installed.cmake

static std::string look() { // everything that a theme changes
    using namespace style;
    std::string out = themes::write(themes::active, {});
    for (const float size : { (float)general::rounding, (float)general::rounding_window, (float)general::rounding_popup, general::padding.x, general::padding.y, general::spacing.x, general::spacing.y,
             frame::size_padding.x, frame::size_padding.y, frame::border_size, scrollbar::width, style::layout::gap, titlebar::height, sidebar::width, groupbox::height, general::main_color.value.x, general::main_color.value.y })
        out += std::to_string(size) + ' ';
    for (const themes::t_theme* theme : { &themes::dark, &themes::light, &themes::graphite })
        out += themes::write(*theme, {});
    return out;
}

#ifdef _WIN32
static std::string in_the_exe(LPCWSTR type) { // the resource with the number 1
    const HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(1), type);
    const HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
    return loaded ? std::string((const char*)LockResource(loaded), SizeofResource(nullptr, found)) : std::string();
}

static std::wstring version(const wchar_t* name) {
    std::string all = in_the_exe(MAKEINTRESOURCEW(16)); // a copy, VerQueryValue() writes into it
    all.resize(all.size() * 2);
    void* text = nullptr;
    UINT size = 0;
    return VerQueryValueW(all.data(), (std::wstring(L"\\StringFileInfo\\000004b0\\") + name).c_str(), &text, &size) && size ? std::wstring((const wchar_t*)text) : L"";
}

static bool has_icon(int size) { // a purple disc on nothing
    const HICON icon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
    ICONINFO info = {};
    BITMAP color = {};
    if (!icon || !GetIconInfo(icon, &info) || !GetObjectW(info.hbmColor, sizeof(color), &color))
        return false;
    std::vector<unsigned char> pixels((size_t)color.bmWidth * color.bmHeight * 4);
    BITMAPINFO as = {};
    as.bmiHeader = { sizeof(as.bmiHeader), color.bmWidth, -color.bmHeight, 1, 32 };
    const HDC screen = GetDC(nullptr);
    GetDIBits(screen, info.hbmColor, 0, (UINT)color.bmHeight, pixels.data(), &as, DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen);
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    DestroyIcon(icon);
    const unsigned char* const middle = &pixels[((size_t)size / 2 * size + size / 2) * 4]; // blue first
    return color.bmWidth == size && color.bmHeight == size && middle[0] > 150 && middle[1] < 100 && middle[3] == 255 && pixels[3] == 0;
}

static void program() {
    const char* const start = (const char*)GetModuleHandleW(nullptr);
    const IMAGE_OPTIONAL_HEADER& header = ((const IMAGE_NT_HEADERS*)(start + ((const IMAGE_DOS_HEADER*)start)->e_lfanew))->OptionalHeader;
#ifdef NDEBUG
    check(header.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI, "it opens no console");
#ifdef _MSC_VER
    const DWORD loads = header.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG].VirtualAddress;
    check(loads && ((const IMAGE_LOAD_CONFIG_DIRECTORY*)(start + loads))->DependentLoadFlags == LOAD_LIBRARY_SEARCH_SYSTEM32, "only windows' own dlls are loaded with it");
#endif
#else
    check(header.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_CUI, "a debug build has a console");
#endif
    check(version(L"FileDescription") == L"\"M\x00f6we\" & \\Co, 100%" && version(L"ProductName") == version(L"FileDescription"), "the .exe says what the app is called");
    check(version(L"FileVersion") == L"1.2.3-beta" && version(L"ProductVersion") == L"1.2.3-beta", "and which version it is");
    check(version(L"Comments") == L"Only a test; of \"everything\"" && version(L"CompanyName") == L"\x00c5sa", "what it's for, and who made it");
    std::string numbers = in_the_exe(MAKEINTRESOURCEW(16));
    void* fixed = nullptr;
    UINT size = 0;
    numbers.resize(numbers.size() * 2);
    VerQueryValueW(numbers.data(), L"\\", &fixed, &size);
    check(fixed && ((const VS_FIXEDFILEINFO*)fixed)->dwFileVersionMS == 0x10002 && ((const VS_FIXEDFILEINFO*)fixed)->dwFileVersionLS == 0x30000, "in numbers too");
    bool all = true;
    for (const int icon : { 16, 20, 24, 32, 40, 48, 64, 96, 128, 256 })
        all = has_icon(icon) && all;
    check(all, "its icon is there in every size");
    const std::string manifest = in_the_exe(MAKEINTRESOURCEW(24));
    check(manifest.find("longPathAware") != std::string::npos && manifest.find("Microsoft.Windows.Common-Controls") != std::string::npos, "its manifest is there");
    if (!GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) { // it doesn't read all of it
        check(GetACP() == 65001, "text is utf-8 for windows too");
        check(AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2), "windows doesn't stretch it");
    }
}
#endif

int main() {
    check(platform::app_name == "\"M\xC3\xB6we\" & \\Co, 100%" && platform::app_id == "com.example.celosui-checks" && platform::app_version == "1.2.3-beta", "the app knows what it's called");
    const std::string before = look();
    initialize::context();
    check(before == look() && before.find("dark") != std::string::npos, "the themes are there before main()");
#ifdef _WIN32
    program();
    check(platform::icon_png.empty(), "the icon is only in the .exe");
#else
    const platform::t_icon icon(platform::icon_png.data(), (int)platform::icon_png.size());
    check(icon.width == 256 && icon.height == 256 && icon.rgba[(128 * 256 + 128) * 4 + 2] > 150 && icon.rgba[3] == 0, "its icon is there");
#endif
    check(testing::start(), "it's tested like any other");
    return testing::finish();
}
