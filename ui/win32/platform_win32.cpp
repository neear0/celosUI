#include "../win32/ui_win32.h"

// celosia::platform on top of the Win32 window and D3D11 device in this folder

static HWND hwnd = nullptr;
static bool backends = false; // ImGui's dx11 backend is initialized
static ImVec2 client_size; // from the window's events, 0 while it's minimized. the frame's off-screen
static celosia::platform::e_window_state state = celosia::platform::window_normal;
static celosia::platform::e_window_state before_full = celosia::platform::window_normal;
static ImRect normal_rect; // while it's maximized or full screen, the size is at scale 1
static UINT window_dpi = USER_DEFAULT_SCREEN_DPI;
static bool closing = false; // close()
static bool composed = false; // the window only shows what goes through directcomposition, see d3d::composed()
static float frame_time = 1.f / 60.f; // of the monitor the window opened on
static HWINEVENTHOOK foreground_hook = nullptr;

static void set_frame(bool on) { // the system only snaps and maximizes a window with a frame. it's never seen, wnd_proc() gives all of the window to the ui
    const LONG_PTR frame = WS_THICKFRAME | WS_MAXIMIZEBOX, style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, on ? style | frame : style & ~frame);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

static ImRect placement() { // where it goes back to from being maximized or snapped
    WINDOWPLACEMENT place = { sizeof(place) };
    MONITORINFO monitor = { sizeof(monitor) };
    if (!GetWindowPlacement(hwnd, &place) || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        return celosia::platform::window_rect();
    const RECT& r = place.rcNormalPosition; // from the corner of the work area
    const ImVec2 offset((float)(monitor.rcWork.left - monitor.rcMonitor.left), (float)(monitor.rcWork.top - monitor.rcMonitor.top));
    return ImRect(ImVec2((float)r.left, (float)r.top) + offset, ImVec2((float)r.right, (float)r.bottom) + offset);
}

void celosia_win32::window::resized(ImVec2 size, bool maximized) {
    client_size = size;
    if (!hwnd || size.x <= 0.f || state == celosia::platform::window_fullscreen)
        return;
    if (maximized && state == celosia::platform::window_normal) { // by maximize(), or by the system's own ways to
        const ImRect rect = placement();
        normal_rect = ImRect(rect.Min, rect.Min + rect.GetSize() / celosia::style::scale);
    }
    state = maximized ? celosia::platform::window_maximized : celosia::platform::window_normal;
}

RECT celosia_win32::window::client_area(HWND hwnd, const RECT& window) {
    MONITORINFO monitor = { sizeof(monitor) }; // a maximized window's frame is past the edges of the screen
    if (state != celosia::platform::window_fullscreen && IsZoomed(hwnd) && GetMonitorInfoW(MonitorFromRect(&window, MONITOR_DEFAULTTONEAREST), &monitor))
        return monitor.rcWork;
    return window;
}

void celosia_win32::window::rescaled(UINT dpi, ImVec2 pos) {
    if (dpi == window_dpi)
        return;
    celosia::style::set_scale(celosia::style::scale * dpi / window_dpi);
    window_dpi = dpi;
    if (state == celosia::platform::window_normal)
        celosia::platform::set_window_rect(ImRect(pos, pos + celosia::ui::size));
    else
        refit();
}

void celosia_win32::window::refit() { // the monitor it's on, without the taskbar unless it's full screen
    MONITORINFO monitor = { sizeof(monitor) };
    if (state == celosia::platform::window_normal || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        return;
    const RECT& r = state == celosia::platform::window_fullscreen ? monitor.rcMonitor : monitor.rcWork;
    celosia::platform::set_window_rect(ImRect((float)r.left, (float)r.top, (float)r.right, (float)r.bottom));
}

static bool create_renderer() { // ImGui's and the effects', on the device
    ImGui_ImplDX11_Init(celosia_win32::d3d::device, celosia_win32::d3d::device_context);
    backends = true;
    return celosia_win32::effect_renderer::create();
}

bool celosia::platform::create(const char* title, ImVec2 pos, ImVec2 size) {
    std::wstring title_wide;
    title_wide.resize(MultiByteToWideChar(CP_UTF8, 0, title, -1, nullptr, 0));
    MultiByteToWideChar(CP_UTF8, 0, title, -1, title_wide.data(), (int)title_wide.size());

    if (!celosia_win32::d3d::create_device(size)) {
        destroy(); // undoes whatever got made so far
        return false;
    }
    composed = celosia_win32::d3d::composed();
    hwnd = celosia_win32::window::create(title_wide.c_str(), pos, size, (topmost ? WS_EX_TOPMOST : 0) | (composed ? WS_EX_NOREDIRECTIONBITMAP : WS_EX_LAYERED));
    if (!hwnd) {
        destroy();
        return false;
    }
    // the scale of the monitor it opened on, 1 unless the process is dpi aware (main.cpp makes it so). set_scale() takes
    // ui::size along with the other sizes, the window and the swapchain follow it
    celosia_win32::ui_automation::refresh_preferences();
    ui::size = size * style::scale;
    window_dpi = GetDpiForWindow(hwnd);
    style::set_scale((float)window_dpi / USER_DEFAULT_SCREEN_DPI);
    state = window_normal;
    closing = false;
    SetWindowPos(hwnd, nullptr, 0, 0, (int)ui::size.x, (int)ui::size.y, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    MONITORINFOEXW monitor = {};
    monitor.cbSize = sizeof(monitor);
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &monitor) && EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1)
        frame_time = 1.f / (float)mode.dmDisplayFrequency;
    if (!celosia_win32::d3d::create_swapchain(hwnd) || !create_renderer()) {
        destroy();
        return false;
    }

    if (!composed)
        celosia_win32::window::enable_transparency(hwnd);
    celosia_win32::window::enable_blur(hwnd, style::window::background == style::window::blur ? 4 : 0);
    if (resizable) {
        const DWMNCRENDERINGPOLICY policy = DWMNCRP_DISABLED; // no shadow
        DwmSetWindowAttribute(hwnd, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy));
        const DWORD corners = 1; // DWMWCP_DONOTROUND for DWMWA_WINDOW_CORNER_PREFERENCE, the ui rounds its own. only windows 11 has it
        celosia_win32::window::layouts = SUCCEEDED(DwmSetWindowAttribute(hwnd, 33, &corners, sizeof(corners)));
        set_frame(true);
    }
    celosia_win32::window::show(hwnd);
    if (topmost) // another topmost window can only get above this one when a window comes to the front, windows says so between two poll()s
        foreground_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
            [](HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) { bring_to_top(); }, 0, 0, WINEVENT_OUTOFCONTEXT);
    return true;
}

bool celosia::platform::create_offscreen(ImVec2 size) {
    client_size = size;
    ui::size = size;
    style::window::background = style::window::shader;
    if (!celosia_win32::d3d::create_offscreen_device((int)size.x, (int)size.y) || !create_renderer()) {
        destroy();
        return false;
    }
    return true;
}

static std::string offscreen_clipboard; // tests don't touch the user's

std::string celosia::platform::clipboard() {
    if (!hwnd)
        return offscreen_clipboard;
    std::string out;
    if (!OpenClipboard(hwnd))
        return out;
    if (const HANDLE data = GetClipboardData(CF_UNICODETEXT))
        if (const wchar_t* text = (const wchar_t*)GlobalLock(data)) {
            const int length = (int)wcsnlen(text, GlobalSize(data) / sizeof(wchar_t));
            out.resize(WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr));
            WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), (int)out.size(), nullptr, nullptr);
            GlobalUnlock(data);
        }
    CloseClipboard();
    return out;
}

void celosia::platform::set_clipboard(const std::string& text) {
    if (!hwnd) {
        offscreen_clipboard = text;
        return;
    }
    std::wstring lines; // other apps expect \r\n
    lines.resize(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0));
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), lines.data(), (int)lines.size());
    for (size_t i = lines.find(L'\n'); i != std::wstring::npos; i = lines.find(L'\n', i + 2))
        lines.insert(i, 1, L'\r');
    const size_t bytes = (lines.size() + 1) * sizeof(wchar_t);
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory)
        return;
    memcpy(GlobalLock(memory), lines.c_str(), bytes);
    GlobalUnlock(memory);
    if (!OpenClipboard(hwnd)) {
        GlobalFree(memory);
        return;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, memory)) // otherwise it's the clipboard's now
        GlobalFree(memory);
    CloseClipboard();
}

void celosia::platform::set_cursor(ui::e_cursor cursor) {
    if (!hwnd)
        return;
    const LPCTSTR shapes[] = { IDC_ARROW, IDC_IBEAM, IDC_SIZEWE, IDC_SIZENS, IDC_SIZENWSE, IDC_SIZENESW };
    celosia_win32::window::cursor = shapes[cursor];
    if (POINT pos; GetCursorPos(&pos) && WindowFromPoint(pos) == hwnd)
        SetCursor(LoadCursor(nullptr, celosia_win32::window::cursor));
}

void celosia::platform::set_text_input(const ImRect* cursor) {
    static bool on = true; // a new window has the input method on
    if (!hwnd)
        return;
    if (on != (cursor != nullptr)) { // off, the letters an app uses as shortcuts don't start one
        on = cursor != nullptr;
        ImmAssociateContextEx(hwnd, nullptr, on ? IACE_DEFAULT : 0);
    }
    static ImRect last;
    if (!on || (cursor->Min.x == last.Min.x && cursor->Min.y == last.Min.y && cursor->Max.x == last.Max.x && cursor->Max.y == last.Max.y))
        return;
    last = *cursor;
    if (const HIMC context = ImmGetContext(hwnd)) {
        const POINT pos = { (LONG)cursor->Min.x, (LONG)cursor->Min.y };
        COMPOSITIONFORM composition = { CFS_FORCE_POSITION, pos, {} };
        ImmSetCompositionWindow(context, &composition);
        CANDIDATEFORM candidates = { 0, CFS_EXCLUDE, pos, { pos.x, pos.y, (LONG)cursor->Max.x, (LONG)cursor->Max.y } }; // next to the line, not over it
        ImmSetCandidateWindow(context, &candidates);
        ImmReleaseContext(hwnd, context);
    }
}

void celosia::platform::end_composition() {
    if (!hwnd)
        return;
    if (const HIMC context = ImmGetContext(hwnd)) {
        ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
        ImmReleaseContext(hwnd, context);
    }
}

bool celosia::platform::poll() {
    if (!hwnd)
        return true;
    ui::pace(frame_time);
    if (!device_lost)
        celosia_win32::d3d::wait_until_ready(); // presenting would wait for it, with input that's old by then
    if (const float wait = ui::wait_time(); wait > 0.f) {
        MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD)(wait * 1000.f), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        ui::slept();
    }

    MSG msg;
    bool running = true;
    while (PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
        if (msg.message == WM_QUIT)
            running = false;
    }
    return running && !closing;
}

void celosia::platform::wake() {
    if (hwnd)
        PostMessageW(hwnd, WM_NULL, 0, 0);
}

void celosia::platform::new_frame() {
    if (!device_lost) {
        celosia_win32::d3d::resize(client_size);
        recover_device(); // when that found it's gone
    }
    if (device_lost)
        return;
    celosia_win32::effect_renderer::update_backdrop();
    ImGui_ImplDX11_NewFrame();
}

void celosia::platform::present() {
    if (device_lost)
        return;
    resources::fonts::upload();
    const float clear_color_with_alpha[4] = { 0,0,0,0 };
    frame_stats.copied_pixels = 0;
    if (measure_gpu)
        celosia_win32::d3d::begin_timer();
    celosia_win32::d3d::device_context->OMSetRenderTargets(1, &celosia_win32::d3d::render_target_view, nullptr);
    celosia_win32::d3d::device_context->ClearRenderTargetView(celosia_win32::d3d::render_target_view, clear_color_with_alpha);

    effects::prepare(core::draw_data());
    celosia_win32::effect_renderer::upload_batch();
    ImGui_ImplDX11_RenderDrawData(core::draw_data());
    if (measure_gpu)
        celosia_win32::d3d::end_timer();
    if (celosia_win32::d3d::swapchain)
        celosia_win32::d3d::present();
    else {
        celosia_win32::d3d::device_context->Flush();
        celosia_win32::d3d::look_for_loss();
    }
    celosia_win32::d3d::report_debug_messages();
}

std::vector<unsigned char> celosia::platform::capture() {
    if (celosia_win32::d3d::swapchain || !celosia_win32::d3d::render_target_view)
        return {};
    ID3D11Resource* frame = nullptr;
    celosia_win32::d3d::render_target_view->GetResource(&frame);
    D3D11_TEXTURE2D_DESC desc;
    ((ID3D11Texture2D*)frame)->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D* readable = nullptr;
    std::vector<unsigned char> pixels;
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(celosia_win32::d3d::device->CreateTexture2D(&desc, nullptr, &readable))) {
        celosia_win32::d3d::device_context->CopyResource(readable, frame);
        if (SUCCEEDED(celosia_win32::d3d::device_context->Map(readable, 0, D3D11_MAP_READ, 0, &mapped))) {
            pixels.resize((size_t)desc.Width * desc.Height * 4);
            for (UINT y = 0; y < desc.Height; y++)
                memcpy(&pixels[(size_t)y * desc.Width * 4], (const unsigned char*)mapped.pData + (size_t)y * mapped.RowPitch, (size_t)desc.Width * 4);
            celosia_win32::d3d::device_context->Unmap(readable, 0);
        }
        readable->Release();
    }
    frame->Release();
    return pixels;
}

static void destroy_device() { // with everything on it
    if (backends) {
        ImGui_ImplDX11_Shutdown();
        backends = false;
    }
    celosia_win32::effect_renderer::destroy();
    celosia_win32::d3d::destroy_device();
}

bool celosia::platform::renew_device() {
    destroy_device();
    if (!hwnd)
        return celosia_win32::d3d::create_offscreen_device((int)client_size.x, (int)client_size.y) && create_renderer();
    return celosia_win32::d3d::create_device(client_size) && celosia_win32::d3d::composed() == composed && celosia_win32::d3d::create_swapchain(hwnd) && create_renderer();
}

void celosia::platform::destroy() {
    if (hwnd)
        celosia_win32::ui_automation::destroy(hwnd);
    show_preview({});
    if (foreground_hook) {
        UnhookWinEvent(foreground_hook);
        foreground_hook = nullptr;
    }
    resources::images::clear();
    resources::fonts::release();
    destroy_textures();
    destroy_device();
    device_lost = false;
    celosia_win32::window::destroy();
    hwnd = nullptr;
    state = window_normal;
}

bool celosia::platform::key_held(int key) {
    if (!hwnd) // off-screen, the real keyboard isn't for it
        return false;
    if ((key == keys::mouse_left || key == keys::mouse_right) && GetSystemMetrics(SM_SWAPBUTTON)) // GetAsyncKeyState() reads the physical buttons, keys are the logical ones
        key = key == keys::mouse_left ? keys::mouse_right : keys::mouse_left;
    return GetAsyncKeyState(key) & 0x8000;
}

ImVec2 celosia::platform::cursor_pos() {
    if (!hwnd)
        return ImVec2(-FLT_MAX, -FLT_MAX);
    POINT p;
    if (GetCursorPos(&p))
        return ImVec2((float)p.x, (float)p.y);
    return ImVec2(0, 0);
}

ImVec2 celosia::platform::display_size() {
    return client_size;
}

ImVec2 celosia::platform::framebuffer_scale() { // the window is dpi aware, a unit is a pixel
    return ImVec2(1.f, 1.f);
}

ImRect celosia::platform::window_rect() {
    if (!hwnd)
        return ImRect(ImVec2(0.f, 0.f), client_size);
    RECT r;
    GetWindowRect(hwnd, &r);
    if (IsZoomed(hwnd) && !IsIconic(hwnd)) { // without the frame past the screen's edges
        GetClientRect(hwnd, &r);
        MapWindowPoints(hwnd, nullptr, (POINT*)&r, 2);
    }
    return ImRect((float)r.left, (float)r.top, (float)r.right, (float)r.bottom);
}

ImVec2 celosia::platform::screen_size() {
    return ImVec2((float)GetSystemMetrics(SM_CXSCREEN), (float)GetSystemMetrics(SM_CYSCREEN));
}

celosia::platform::t_screen celosia::platform::screen_at(ImVec2 pos) {
    t_screen screen;
    MONITORINFO monitor = { sizeof(monitor) };
    if (GetMonitorInfoW(MonitorFromPoint({ (LONG)pos.x, (LONG)pos.y }, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const RECT& all = monitor.rcMonitor, &work = monitor.rcWork;
        screen.all = ImRect((float)all.left, (float)all.top, (float)all.right, (float)all.bottom);
        screen.work = ImRect((float)work.left, (float)work.top, (float)work.right, (float)work.bottom);
    }
    BOOL snaps = TRUE;
    if (SystemParametersInfoW(SPI_GETWINARRANGING, 0, &snaps, 0))
        screen.snaps = snaps;
    return screen;
}

ImVec2 celosia::platform::size_before_snap() { // windows remembers another size for it than it has
    if (!hwnd || state != window_normal || !resizable)
        return ImVec2(0.f, 0.f);
    const ImVec2 size = placement().GetSize(), now = window_rect().GetSize();
    return size.x != now.x || size.y != now.y ? size : ImVec2(0.f, 0.f);
}

void celosia::platform::move(ImVec2 pos) {
    if (hwnd)
        celosia_win32::window::move(hwnd, pos);
}

void celosia::platform::resize(ImVec2 size) {
    if (hwnd && state == window_normal && client_size.x > 0.f && (size.x != client_size.x || size.y != client_size.y))
        SetWindowPos(hwnd, nullptr, 0, 0, (int)size.x, (int)size.y, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void celosia::platform::set_window_rect(ImRect rect) {
    if (hwnd)
        SetWindowPos(hwnd, nullptr, (int)rect.Min.x, (int)rect.Min.y, (int)rect.GetWidth(), (int)rect.GetHeight(), SWP_NOZORDER | SWP_NOACTIVATE);
}

celosia::platform::e_window_state celosia::platform::window_state() { return state; }

static void change_state(celosia::platform::e_window_state to) {
    using namespace celosia;
    if (!hwnd || state == to)
        return;
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    if (to == platform::window_maximized && state == platform::window_normal) {
        ShowWindow(hwnd, SW_MAXIMIZE); // resized() does the rest
        return;
    }
    if (state == platform::window_normal) {
        const ImRect rect = platform::window_rect();
        normal_rect = ImRect(rect.Min, rect.Min + rect.GetSize() / style::scale);
    }
    state = to;
    if (platform::resizable)
        set_frame(state != platform::window_fullscreen); // full screen there's nothing to snap
    if (state != platform::window_normal)
        celosia_win32::window::refit();
    else {
        if (IsZoomed(hwnd))
            ShowWindow(hwnd, SW_RESTORE);
        const ImVec2 size = normal_rect.GetSize() * style::scale;
        platform::set_window_rect(ImRect(normal_rect.Min, normal_rect.Min + ImVec2(IM_ROUND(size.x), IM_ROUND(size.y))));
    }
}

void celosia::platform::maximize() {
    if (resizable && state == window_normal)
        change_state(window_maximized);
}

void celosia::platform::fullscreen() {
    if (state != window_fullscreen)
        before_full = state;
    change_state(window_fullscreen);
}

void celosia::platform::restore() {
    if (hwnd && IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    else
        change_state(state == window_fullscreen ? before_full : window_normal);
}

void celosia::platform::minimize() {
    if (hwnd)
        ShowWindow(hwnd, SW_MINIMIZE);
}

void celosia::platform::close() { closing = true; }

void celosia::platform::show_preview(const t_preview& preview) {
    if (hwnd)
        celosia_win32::window::show_preview(hwnd, preview);
}

void* celosia::platform::native_window() { return hwnd; }

void celosia::platform::bring_to_top() { // back above other topmost windows that opened since, without taking the focus
    if (hwnd && topmost)
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

bool celosia::platform::blur_supported() {
    return hwnd != nullptr; // there's no desktop behind an off-screen frame
}

void celosia::platform::set_blur(bool enabled) { // 4 is acrylic blur behind the window, 0 turns it off
    if (hwnd)
        celosia_win32::window::enable_blur(hwnd, enabled ? 4 : 0);
}

void* celosia::platform::make_texture(const unsigned char* rgba, int width, int height) { // the shader resource view, ImGui's dx11 backend draws with it
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT; // change_texture()
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data = { rgba, (UINT)width * 4, 0 };

    ID3D11Texture2D* texture = nullptr;
    if (FAILED(celosia_win32::d3d::device->CreateTexture2D(&desc, &data, &texture))) {
        celosia_win32::d3d::look_for_loss();
        return nullptr;
    }
    ID3D11ShaderResourceView* view = nullptr;
    celosia_win32::d3d::device->CreateShaderResourceView(texture, nullptr, &view);
    texture->Release(); // the view keeps it alive
    return view;
}

bool celosia::platform::change_texture(void* native, const unsigned char* rgba, int image_width, int x, int y, int width, int height) {
    ID3D11Resource* resource = nullptr;
    ((ID3D11ShaderResourceView*)native)->GetResource(&resource);
    const D3D11_BOX box = { (UINT)x, (UINT)y, 0, (UINT)(x + width), (UINT)(y + height), 1 };
    celosia_win32::d3d::device_context->UpdateSubresource(resource, 0, &box, rgba + ((size_t)y * image_width + x) * 4, (UINT)image_width * 4, 0);
    resource->Release();
    return true;
}

void celosia::platform::free_texture(void* native) {
    ((ID3D11ShaderResourceView*)native)->Release();
}
