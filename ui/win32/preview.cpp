#include "../win32/ui_win32.h"
#include <algorithm>

// platform::show_preview(): a see-through window right under ours. windows keeps its picture, so it's only drawn when it's another one
// and fading it costs next to nothing

using celosia::platform::t_preview;

static HWND see_through = nullptr;
static t_preview shown;

static void draw(uint32_t* to, const t_preview& preview, int width, int height) {
    int corner = 0;
    const std::vector<uint32_t> pixels = celosia::platform::preview_corners(preview, &corner);
    const int size = corner * 2 + 1;
    for (int y = 0; y < height; y++, to += width) { // the ones in the middle are as long as it takes
        const uint32_t* line = &pixels[(size_t)(y < corner ? y : y >= height - corner ? y - height + size : corner) * size];
        std::copy_n(line, corner, to);
        std::fill_n(to + corner, width - corner * 2, line[corner]);
        std::copy_n(line + corner + 1, corner, to + width - corner);
    }
}

void celosia_win32::window::show_preview(HWND over, const t_preview& preview) {
    if (preview.opacity <= 0.f) {
        if (see_through)
            DestroyWindow(see_through);
        see_through = nullptr;
        return;
    }
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, (BYTE)(saturate(preview.opacity) * 255.f + 0.5f), AC_SRC_ALPHA };
    if (see_through && preview.same_picture(shown)) {
        if (preview.opacity != shown.opacity)
            UpdateLayeredWindow(see_through, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &blend, ULW_ALPHA);
        shown = preview;
        return;
    }
    if (!see_through)
        see_through = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (celosia::platform::topmost ? WS_EX_TOPMOST : 0), L"Static", L"",
            WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandle(nullptr), nullptr); // transparent: the mouse goes through
    shown = preview;

    SIZE size = { larger((LONG)preview.rect.GetWidth(), 1L), larger((LONG)preview.rect.GetHeight(), 1L) };
    POINT pos = { (LONG)preview.rect.Min.x, (LONG)preview.rect.Min.y }, from = {};
    BITMAPINFO info = {};
    info.bmiHeader = { sizeof(info.bmiHeader), size.cx, -size.cy, 1, 32, BI_RGB }; // from the top down
    void* pixels = nullptr;
    const HDC dc = CreateCompatibleDC(nullptr);
    if (const HBITMAP picture = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0)) {
        draw((uint32_t*)pixels, preview, size.cx, size.cy);
        const HGDIOBJ before = SelectObject(dc, picture);
        UpdateLayeredWindow(see_through, nullptr, &pos, &size, dc, &from, 0, &blend, ULW_ALPHA);
        SelectObject(dc, before);
        DeleteObject(picture);
    }
    DeleteDC(dc);
    SetWindowPos(see_through, over, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW); // right behind that one
}
