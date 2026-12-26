#include "../win32/ui_win32.h"

// windows' own kind of icon, out of a picture and back

using namespace celosia;

HICON celosia_win32::as_icon(const platform::t_icon& picture, int size) {
    const platform::t_icon icon = picture.sized(size);
    if (icon.width <= 0)
        return nullptr;
    const size_t width = icon.width, height = icon.height, mask = (width + 31) / 32 * 4 * height; // nothing of it is cut out, it has an alpha
    const BITMAPINFOHEADER header = { sizeof(header), icon.width, icon.height * 2, 1, 32 }; // the mask counts too
    std::vector<unsigned char> bytes((const unsigned char*)&header, (const unsigned char*)(&header + 1));
    bytes.reserve(bytes.size() + width * height * 4 + mask);
    for (size_t y = height; y-- > 0; ) // from the bottom up
        for (size_t x = 0; x < width; x++) {
            const unsigned char* const pixel = &icon.rgba[(y * width + x) * 4];
            bytes.insert(bytes.end(), { pixel[2], pixel[1], pixel[0], pixel[3] });
        }
    bytes.resize(bytes.size() + mask);
    return CreateIconFromResourceEx(bytes.data(), (DWORD)bytes.size(), TRUE, 0x00030000, icon.width, icon.height, LR_DEFAULTCOLOR);
}

HICON celosia_win32::own_icon(int size) {
    struct t_found { HICON icon; int size; } found = { nullptr, size };
    EnumResourceNamesW(nullptr, (LPCWSTR)RT_GROUP_ICON, [](HMODULE program, LPCWSTR, LPWSTR name, LONG_PTR to) -> BOOL {
        t_found& found = *(t_found*)to;
        found.icon = (HICON)LoadImageW(program, name, IMAGE_ICON, found.size, found.size, LR_DEFAULTCOLOR);
        return FALSE; // the first one is the one that windows shows for the .exe
    }, (LONG_PTR)&found);
    return found.icon;
}

platform::t_icon celosia_win32::picture_of(HICON icon) {
    platform::t_icon out;
    ICONINFO info = {};
    BITMAP color = {};
    if (!icon || !GetIconInfo(icon, &info))
        return out;
    if (info.hbmColor && GetObjectW(info.hbmColor, sizeof(color), &color)) {
        out = platform::t_icon(std::vector<unsigned char>((size_t)color.bmWidth * color.bmHeight * 4), color.bmWidth, color.bmHeight);
        BITMAPINFO as = {};
        as.bmiHeader = { sizeof(as.bmiHeader), color.bmWidth, -color.bmHeight, 1, 32 };
        const HDC screen = GetDC(nullptr);
        GetDIBits(screen, info.hbmColor, 0, color.bmHeight, out.rgba.data(), &as, DIB_RGB_COLORS);
        ReleaseDC(nullptr, screen);
        bool seen = false; // an old one has no alpha
        for (size_t i = 0; i < out.rgba.size(); i += 4) {
            std::swap(out.rgba[i], out.rgba[i + 2]);
            seen |= out.rgba[i + 3] != 0;
        }
        for (size_t i = 3; !seen && i < out.rgba.size(); i += 4)
            out.rgba[i] = 255;
    }
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    return out;
}
