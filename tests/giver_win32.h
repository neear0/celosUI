#pragma once
#include <windows.h>
#include <ole2.h>
#include <shldisp.h>
#include <shlobj.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// another program for the window test on windows: what it has can be dragged to a window or is in the clipboard. it's on a thread of its
// own, for windows that's the same as another program. the mouse belongs to the window it was pressed in, so it has one in the corner

class t_giver {
public:
    struct t_thing {
        const wchar_t* format; // null for files, their paths with a zero after each
        std::string bytes;
        LONG which = -1;       // of several files, for their contents
        bool in_parts = false; // as a stream
    };
    std::atomic<bool> begun = false; // it's dragged
    std::atomic<int> answers = 0;    // of the windows it was dragged over
    std::atomic<bool> taken = false; // the last one of them
    std::atomic<bool> finished = false;
    std::atomic<bool> waited = false; // it was told that it can stop waiting

    t_giver() : thread([this] { run(); }) {
        while (!ready)
            Sleep(1);
    }
    ~t_giver() {
        stops = true;
        thread.join();
    }
    void has(const std::vector<t_thing>& what, bool can_wait = false) { // can_wait: for another thread to read it, also after it was dropped
        const std::lock_guard lock(mutex);
        things = what;
        waits = can_wait;
        begun = finished = taken = waited = false;
        answers = 0;
    }
    void drag() { goes = true, drops = leaves = pressed = false; } // from when the mouse is pressed in the corner, 5 pixels from the edges
    void drop() { drops = true; }
    void leave() { leaves = true; }
    void copy() {
        copies = true;
        for (int i = 0; copies && i < 5000; i++)
            Sleep(1);
    }

    static std::string wide(const std::wstring& text) { return std::string((const char*)text.data(), (text.size() + 1) * sizeof(wchar_t)); }
    static t_thing files(const std::vector<std::wstring>& paths) {
        DROPFILES header = { sizeof(DROPFILES), {}, FALSE, TRUE };
        std::string bytes((const char*)&header, sizeof(header));
        for (const std::wstring& path : paths)
            bytes += wide(path);
        return { nullptr, bytes + wide(L"") };
    }
    static t_thing names(const std::vector<std::pair<const wchar_t*, DWORD>>& files) { // with their sizes, 0 when it doesn't say
        const UINT count = (UINT)files.size();
        std::string bytes((const char*)&count, sizeof(count));
        for (const auto& [name, size] : files) {
            FILEDESCRIPTORW file = {};
            file.dwFlags = size ? FD_FILESIZE : 0;
            file.nFileSizeLow = size;
            wcscpy_s(file.cFileName, name);
            bytes.append((const char*)&file, sizeof(file));
        }
        return { L"FileGroupDescriptorW", bytes };
    }

private:
    class t_object final : public IDataObject, public IDropSource, public IDataObjectAsyncCapability {
    public:
        explicit t_object(t_giver& from) : from(from) {}
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            if (id == IID_IUnknown || id == IID_IDataObject)
                *out = (IDataObject*)this;
            else if (id == IID_IDropSource)
                *out = (IDropSource*)this;
            else if (id == __uuidof(IDataObjectAsyncCapability) && from.waits)
                *out = (IDataObjectAsyncCapability*)this;
            else {
                *out = nullptr;
                return E_NOINTERFACE;
            }
            AddRef();
            return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&count); }
        ULONG STDMETHODCALLTYPE Release() override {
            const LONG left = InterlockedDecrement(&count);
            if (left == 0)
                delete this;
            return (ULONG)left;
        }

        HRESULT STDMETHODCALLTYPE GetData(FORMATETC* asked, STGMEDIUM* out) override {
            const std::lock_guard lock(from.mutex);
            const t_thing* const thing = find(*asked);
            if (!thing)
                return DV_E_FORMATETC;
            *out = {};
            const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, thing->bytes.size());
            memcpy(GlobalLock(memory), thing->bytes.data(), thing->bytes.size());
            GlobalUnlock(memory);
            if (thing->in_parts) {
                out->tymed = TYMED_ISTREAM;
                CreateStreamOnHGlobal(memory, TRUE, &out->pstm);
                out->pstm->Seek({}, STREAM_SEEK_END, nullptr); // some programs leave it like that
            }
            else {
                out->tymed = TYMED_HGLOBAL;
                out->hGlobal = memory;
            }
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
        HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* asked) override {
            const std::lock_guard lock(from.mutex);
            return find(*asked) ? S_OK : DV_E_FORMATETC;
        }
        HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override {
            out->ptd = nullptr;
            return E_NOTIMPL;
        }
        HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
        HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD, IEnumFORMATETC** out) override {
            const std::lock_guard lock(from.mutex);
            std::vector<FORMATETC> all;
            for (const t_thing& thing : from.things)
                all.push_back({ kind(thing), nullptr, DVASPECT_CONTENT, thing.which, (DWORD)(thing.in_parts ? TYMED_ISTREAM : TYMED_HGLOBAL) });
            return SHCreateStdEnumFmtEtc((UINT)all.size(), all.data(), out);
        }
        HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
        HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
        HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

        HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL, DWORD) override { return from.drops ? DRAGDROP_S_DROP : from.leaves || from.stops ? DRAGDROP_S_CANCEL : S_OK; }
        HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD effect) override {
            from.taken = effect != DROPEFFECT_NONE;
            from.answers++;
            return DRAGDROP_S_USEDEFAULTCURSORS;
        }

        HRESULT STDMETHODCALLTYPE SetAsyncMode(BOOL) override { return S_OK; }
        HRESULT STDMETHODCALLTYPE GetAsyncMode(BOOL* on) override {
            *on = from.waits;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE StartOperation(IBindCtx*) override {
            on = true;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE InOperation(BOOL* out) override {
            *out = on;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE EndOperation(HRESULT, IBindCtx*, DWORD effect) override {
            on = false;
            from.waited = effect == DROPEFFECT_COPY;
            return S_OK;
        }
        std::atomic<bool> on = false; // it's being read, by another thread

    private:
        ~t_object() = default;
        static CLIPFORMAT kind(const t_thing& thing) { return thing.format ? (UINT_PTR)thing.format < 0x10000 ? (CLIPFORMAT)(UINT_PTR)thing.format : (CLIPFORMAT)RegisterClipboardFormatW(thing.format) : CF_HDROP; }
        const t_thing* find(const FORMATETC& asked) const {
            const auto it = std::find_if(from.things.begin(), from.things.end(), [&](const t_thing& one) { return kind(one) == asked.cfFormat && one.which == asked.lindex && asked.tymed & (one.in_parts ? TYMED_ISTREAM : TYMED_HGLOBAL); });
            return it != from.things.end() ? &*it : nullptr;
        }
        t_giver& from;
        LONG count = 1;
    };

    static LRESULT CALLBACK happens(HWND window, UINT message, WPARAM w, LPARAM l) {
        if (message == WM_LBUTTONDOWN)
            ((t_giver*)GetWindowLongPtrW(window, GWLP_USERDATA))->pressed = true;
        return DefWindowProcW(window, message, w, l);
    }
    static void hear() {
        for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);)
            DispatchMessageW(&message);
    }
    void run() {
        const bool works = SUCCEEDED(OleInitialize(nullptr));
        const WNDCLASSW kind = { .lpfnWndProc = happens, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"another program" };
        RegisterClassW(&kind);
        const HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kind.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, kind.hInstance, nullptr);
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)this);
        ShowWindow(window, SW_SHOWNOACTIVATE);
        ready = true;
        while (works && !stops) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
            hear();
            if (copies) {
                t_object* const object = new t_object(*this);
                OleSetClipboard(object);
                object->Release();
                copies = false;
            }
            if (goes && pressed) {
                goes = pressed = false;
                begun = true;
                t_object* const object = new t_object(*this);
                DWORD effect = DROPEFFECT_NONE;
                const HRESULT how = DoDragDrop(object, object, DROPEFFECT_COPY | DROPEFFECT_MOVE, &effect);
                while (object->on && !stops) {
                    MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
                    hear();
                }
                taken = how == DRAGDROP_S_DROP && effect == DROPEFFECT_COPY;
                finished = true;
                object->Release();
            }
        }
        DestroyWindow(window);
        OleSetClipboard(nullptr);
        OleUninitialize();
    }

    std::vector<t_thing> things;
    bool waits = false;
    std::mutex mutex;
    std::atomic<bool> ready = false, goes = false, pressed = false, drops = false, leaves = false, copies = false, stops = false;
    std::thread thread; // the last one, it uses the others
};
