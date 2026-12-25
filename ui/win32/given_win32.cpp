#include "../win32/ui_win32.h"
#include "../system/given.h"
#include <algorithm>
#include <functional>
#include <ole2.h>
#include <shellapi.h>
#include <shldisp.h>
#include <shlobj.h>
#include <thread>
#include <utility>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

// see system/given.h. what's dragged comes as an object that can be asked for it, and the clipboard is one as well. either has the
// paths of files, or files that aren't on the computer yet: a name for each of them and what's in it, or just a picture

using namespace celosia;

namespace {
    template<class T> struct t_com { // lets go of it at the end of the scope
        T* object = nullptr;
        t_com() = default;
        t_com(const t_com&) = delete;
        ~t_com() { celosia_win32::release(object); }
        T* operator->() const { return object; }
    };
    struct t_ole { // for a thread
        bool on = SUCCEEDED(OleInitialize(nullptr));
        ~t_ole() {
            if (on)
                OleUninitialize();
        }
    };
    struct t_promised { // a file that isn't there yet
        LONG which = 0; // of all that there are
        std::string name;
        size_t size = 0; // 0: it doesn't say
    };
    struct t_files {
        std::vector<std::vector<unsigned char>> bytes;
        bool bitmap = false; // it's one without its file's header
    };
}
using t_bytes = std::vector<unsigned char>;

static CLIPFORMAT kind(const wchar_t* name) { return (CLIPFORMAT)RegisterClipboardFormatW(name); }
static CLIPFORMAT names() { static const CLIPFORMAT is = kind(L"FileGroupDescriptorW"); return is; }
static CLIPFORMAT contents() { static const CLIPFORMAT is = kind(L"FileContents"); return is; }
static CLIPFORMAT png() { static const CLIPFORMAT is = kind(L"PNG"); return is; }

static bool has(IDataObject* data, CLIPFORMAT format) {
    FORMATETC what = { format, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    return data->QueryGetData(&what) == S_OK;
}

static t_bytes read(IDataObject* data, CLIPFORMAT format, LONG which = -1) { // empty when there's none
    FORMATETC what = { format, nullptr, DVASPECT_CONTENT, which, TYMED_HGLOBAL | TYMED_ISTREAM };
    STGMEDIUM medium = {};
    t_bytes out;
    if (FAILED(data->GetData(&what, &medium)))
        return out;
    if (medium.tymed == TYMED_HGLOBAL && medium.hGlobal) {
        if (const unsigned char* const bytes = (const unsigned char*)GlobalLock(medium.hGlobal)) {
            out.assign(bytes, bytes + GlobalSize(medium.hGlobal));
            GlobalUnlock(medium.hGlobal);
        }
    }
    else if (medium.tymed == TYMED_ISTREAM && medium.pstm) {
        constexpr ULONG part = 1 << 16;
        medium.pstm->Seek({}, STREAM_SEEK_SET, nullptr); // some are at their end
        ULONG count = part;
        while (count > 0) {
            const size_t size = out.size();
            out.resize(size + part);
            if (FAILED(medium.pstm->Read(out.data() + size, part, &count)))
                count = 0;
            out.resize(size + count);
        }
    }
    ReleaseStgMedium(&medium);
    return out;
}

static std::vector<std::string> paths_in(HDROP files) {
    std::vector<std::string> out;
    for (UINT i = 0; i < DragQueryFileW(files, 0xFFFFFFFF, nullptr, 0); i++) {
        std::wstring path(DragQueryFileW(files, i, nullptr, 0), L'\0');
        DragQueryFileW(files, i, path.data(), (UINT)path.size() + 1);
        out.push_back(celosia_win32::narrow(path.data(), (int)path.size()));
    }
    return out;
}

static std::vector<t_promised> promised(IDataObject* data) {
    std::vector<t_promised> out;
    const t_bytes bytes = has(data, names()) ? read(data, names()) : t_bytes();
    UINT count = 0;
    if (bytes.size() >= sizeof(count))
        memcpy(&count, bytes.data(), sizeof(count));
    for (UINT i = 0; i < count && offsetof(FILEGROUPDESCRIPTORW, fgd) + (i + 1) * sizeof(FILEDESCRIPTORW) <= bytes.size(); i++) {
        FILEDESCRIPTORW file;
        memcpy(&file, bytes.data() + offsetof(FILEGROUPDESCRIPTORW, fgd) + i * sizeof(file), sizeof(file));
        file.cFileName[MAX_PATH - 1] = 0;
        const std::string name = celosia_win32::narrow(file.cFileName);
        const bool folder = file.dwFlags & FD_ATTRIBUTES && file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY; // what's in it is there too
        if (!folder && !name.ends_with(".url")) // a browser makes one of a link
            out.push_back({ (LONG)i, name, file.dwFlags & FD_FILESIZE && !file.nFileSizeHigh ? file.nFileSizeLow : 0 });
    }
    return out;
}

static given::t_offer offer_of(IDataObject* data) {
    given::t_offer out = { .text = has(data, CF_UNICODETEXT) };
    FORMATETC what = { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    if (STGMEDIUM medium = {}; SUCCEEDED(data->GetData(&what, &medium))) {
        out.paths = paths_in((HDROP)medium.hGlobal);
        ReleaseStgMedium(&medium);
    }
    if (out.paths.empty())
        for (const t_promised& file : promised(data))
            out.names.push_back(file.name);
    if (out.paths.empty() && out.names.empty() && (has(data, png()) || has(data, CF_DIBV5) || has(data, CF_DIB)))
        out.names.push_back("picture.png");
    return out;
}

static t_files files_of(IDataObject* data) { // of what has no paths, in the same order
    t_files out;
    for (const t_promised& file : promised(data)) {
        out.bytes.push_back(read(data, contents(), file.which));
        if (file.size > 0 && out.bytes.back().size() > file.size) // the memory it's in can be larger
            out.bytes.back().resize(file.size);
    }
    if (!out.bytes.empty())
        return out;
    out.bytes.push_back(read(data, png()));
    for (const CLIPFORMAT format : { (CLIPFORMAT)CF_DIBV5, (CLIPFORMAT)CF_DIB })
        if (out.bytes[0].empty()) {
            out.bytes[0] = read(data, format);
            out.bitmap = true;
        }
    return out;
}

static t_bytes png_of(const t_bytes& bitmap) { // gdi reads it, there are many kinds
    BITMAPV5HEADER header = {};
    if (bitmap.size() < sizeof(BITMAPINFOHEADER))
        return {};
    memcpy(&header, bitmap.data(), sizeof(BITMAPINFOHEADER));
    if (header.bV5Size < sizeof(BITMAPINFOHEADER) || header.bV5Size > bitmap.size())
        return {};
    memcpy(&header, bitmap.data(), smaller((size_t)header.bV5Size, sizeof(header)));
    const int width = header.bV5Width, height = header.bV5Height < 0 ? -header.bV5Height : header.bV5Height, bits = header.bV5BitCount;
    if (width <= 0 || height <= 0 || width > 32768 || height > 32768 || (header.bV5Compression != BI_RGB && header.bV5Compression != BI_BITFIELDS))
        return {};
    const size_t colors = header.bV5ClrUsed ? header.bV5ClrUsed : bits <= 8 ? (size_t)1 << bits : 0, masks = header.bV5Size == sizeof(BITMAPINFOHEADER) && header.bV5Compression == BI_BITFIELDS ? 12 : 0;
    const size_t row = ((size_t)width * bits + 31) / 32 * 4;
    size_t start = header.bV5Size + masks + colors * sizeof(RGBQUAD);
    if (header.bV5Compression == BI_BITFIELDS && masks == 0 && bitmap.size() == start + 12 + row * height) // the header has them, but some programs write them again
        start += 12;
    if (bitmap.size() < start || row == 0 || (bitmap.size() - start) / row < (size_t)height)
        return {};

    BITMAPINFO plain = {};
    plain.bmiHeader = { sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
    void* pixels = nullptr;
    const HDC context = CreateCompatibleDC(nullptr);
    const HBITMAP into = CreateDIBSection(context, &plain, DIB_RGB_COLORS, &pixels, nullptr, 0);
    t_bytes out;
    if (into && pixels) {
        const HGDIOBJ before = SelectObject(context, into);
        SetDIBitsToDevice(context, 0, 0, (DWORD)width, (DWORD)height, 0, 0, 0, (UINT)height, bitmap.data() + start, (const BITMAPINFO*)bitmap.data(), DIB_RGB_COLORS);
        GdiFlush();
        t_bytes rgba((size_t)width * height * 4);
        for (size_t i = 0; i < rgba.size(); i += 4) {
            const unsigned char* const bgr = (const unsigned char*)pixels + i;
            rgba[i] = bgr[2], rgba[i + 1] = bgr[1], rgba[i + 2] = bgr[0], rgba[i + 3] = 255;
        }
        if (const DWORD alpha = header.bV5AlphaMask; bits == 32 && (alpha == 0xFF000000 || alpha == 0xFF)) { // gdi leaves that out. when it's 0 everywhere it isn't meant
            const auto alpha_of = [&](size_t pixel) {
                const size_t x = pixel % width, y = pixel / width;
                return bitmap[start + (header.bV5Height > 0 ? height - 1 - y : y) * row + x * 4 + (alpha == 0xFF ? 0 : 3)];
            };
            const size_t count = rgba.size() / 4;
            size_t first = 0;
            while (first < count && alpha_of(first) == 0)
                first++;
            for (size_t i = 0; first < count && i < count; i++)
                rgba[i * 4 + 3] = alpha_of(i);
        }
        out = resources::images::png(rgba, width, height);
        SelectObject(context, before);
    }
    if (into)
        DeleteObject(into);
    DeleteDC(context);
    return out;
}

static std::shared_ptr<given::t_contents> later(std::function<t_files()> read) { // it can take a while, so another thread does it
    const auto out = std::make_shared<given::t_contents>();
    std::thread([out, read = std::move(read)] {
        t_files files = read();
        if (files.bitmap)
            files.bytes[0] = png_of(files.bytes[0]);
        out->files = std::move(files.bytes);
        out->there = true;
        ui::wake();
    }).detach();
    return out;
}

// the clipboard

static DWORD copies = 0; // how often something was put there up to in_clipboard()

given::t_offer celosia::given::in_clipboard() {
    if (!platform::on_screen())
        return offscreen;
    t_ole ole;
    t_com<IDataObject> data;
    copies = GetClipboardSequenceNumber();
    return ole.on && SUCCEEDED(OleGetClipboard(&data.object)) ? offer_of(data.object) : t_offer { .text = true };
}

std::shared_ptr<given::t_contents> celosia::given::copied(const t_offer&) {
    if (!platform::on_screen())
        return just(offscreen_file);
    return later([copies = copies] {
        t_ole ole;
        t_com<IDataObject> data;
        return ole.on && SUCCEEDED(OleGetClipboard(&data.object)) && copies == GetClipboardSequenceNumber() ? files_of(data.object) : t_files();
    });
}

// what's dragged

static std::shared_ptr<given::t_contents> dropped(IDataObject* data) {
    t_com<IDataObjectAsyncCapability> waits; // the other program does, and goes on meanwhile. most only have it for as long as this takes
    BOOL can = FALSE;
    if (IStream* stream = nullptr; SUCCEEDED(data->QueryInterface(IID_PPV_ARGS(&waits.object))) && SUCCEEDED(waits->GetAsyncMode(&can)) && can && SUCCEEDED(waits->StartOperation(nullptr))) {
        if (SUCCEEDED(CoMarshalInterThreadInterfaceInStream(IID_IDataObject, data, &stream)))
            return later([stream] {
                t_ole ole;
                t_com<IDataObject> data;
                t_files out;
                if (FAILED(CoGetInterfaceAndReleaseStream(stream, IID_PPV_ARGS(&data.object))))
                    return out;
                out = files_of(data.object);
                if (t_com<IDataObjectAsyncCapability> waits; SUCCEEDED(data->QueryInterface(IID_PPV_ARGS(&waits.object))))
                    waits->EndOperation(S_OK, nullptr, DROPEFFECT_COPY);
                return out;
            });
        waits->EndOperation(E_FAIL, nullptr, DROPEFFECT_NONE);
    }
    return later([files = files_of(data)]() mutable { return std::move(files); });
}

namespace {
    class t_target final : public IDropTarget { // of one window
    public:
        explicit t_target(HWND window) : window(window) { CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&picture.object)); }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            *out = id == IID_IUnknown || id == IID_IDropTarget ? this : nullptr;
            if (*out)
                AddRef();
            return *out ? S_OK : E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
        ULONG STDMETHODCALLTYPE Release() override {
            const ULONG left = --count;
            if (left == 0)
                delete this;
            return left;
        }
        HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL pos, DWORD* effect) override {
            offer = offer_of(data);
            over(pos, effect);
            if (POINT at = { pos.x, pos.y }; picture.object)
                picture->DragEnter(window, data, &at, *effect);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pos, DWORD* effect) override {
            over(pos, effect);
            if (POINT at = { pos.x, pos.y }; picture.object)
                picture->DragOver(&at, *effect);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE DragLeave() override {
            const ui::meanwhile in(celosia_win32::window::state_of(window));
            given::drag_ends();
            if (picture.object)
                picture->DragLeave();
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL pos, DWORD* effect) override {
            const bool taken = over(pos, effect);
            if (POINT at = { pos.x, pos.y }; picture.object)
                picture->Drop(data, &at, *effect);
            const ui::meanwhile in(celosia_win32::window::state_of(window));
            if (taken)
                given::drop(offer.paths.empty() ? dropped(data) : nullptr);
            else
                given::drag_ends();
            return S_OK;
        }

    private:
        ~t_target() = default;
        bool over(POINTL pos, DWORD* effect) { // what may be done with it, and what is
            const ui::meanwhile in(celosia_win32::window::state_of(window));
            POINT at = { pos.x, pos.y };
            ScreenToClient(window, &at);
            const DWORD can = *effect & DROPEFFECT_COPY ? DROPEFFECT_COPY : *effect & DROPEFFECT_LINK; // it stays where it is
            const bool taken = given::drag(t_vec2((float)at.x, (float)at.y), offer) && can;
            *effect = taken ? can : DROPEFFECT_NONE;
            return taken;
        }

        ULONG count = 1;
        HWND window;
        given::t_offer offer;
        t_com<IDropTargetHelper> picture; // of what's dragged, windows shows it over the window then
    };
}

static void take_files(HWND window, HDROP files) { // a program that uses windows' objects from several threads only gets those, and only once they're dropped
    const ui::meanwhile in(celosia_win32::window::state_of(window));
    POINT at = {};
    DragQueryPoint(files, &at);
    given::drag(t_vec2((float)at.x, (float)at.y), { .paths = paths_in(files) });
    given::drop();
    given::drag_ends();
    DragFinish(files);
}

static std::vector<HWND> takes; // these do

void celosia::given::take_drops() {
    const HWND window = (HWND)platform::native_window();
    if (!window)
        return;
    if (FAILED(OleInitialize(nullptr))) {
        celosia_win32::window::dropped = take_files;
        DragAcceptFiles(window, TRUE);
        return;
    }
    t_target* const target = new t_target(window);
    if (SUCCEEDED(RegisterDragDrop(window, target)))
        takes.push_back(window);
    else // the app has one of its own
        OleUninitialize();
    target->Release();
    celosia_win32::window::goes = [](HWND window) {
        if (!std::erase(takes, window))
            return;
        RevokeDragDrop(window);
        OleUninitialize();
    };
}
