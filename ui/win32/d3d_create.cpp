#include "../win32/ui_win32.h"
#include <utility>

#ifdef _DEBUG
static ID3D11InfoQueue* info_queue = nullptr; // debug layer messages, only there when the layer is installed
#endif

void celosia_win32::d3d::report_debug_messages() {
#ifdef _DEBUG
    if (!info_queue)
        return;
    static const char* severities[] = { "corruption", "error", "warning", "info", "message" };
    for (UINT64 i = 0; i < info_queue->GetNumStoredMessages(); i++) {
        SIZE_T size = 0;
        info_queue->GetMessage(i, nullptr, &size);
        std::string buffer(size, '\0');
        D3D11_MESSAGE* message = (D3D11_MESSAGE*)buffer.data();
        if (SUCCEEDED(info_queue->GetMessage(i, message, &size)))
            std::cerr << "[d3d11] " << severities[message->Severity] << ": " << std::string_view(message->pDescription, message->DescriptionByteLength - 1) << std::endl;
    }
    info_queue->ClearStoredMessages();
#endif
}

using celosia_win32::release;

// a frame is only drawn where it's different from the last one, which the canvas still has. the window has a few images that take
// turns, so the one that's next shows a frame from a while ago. it's given what's new in this one, and windows makes up for the rest
// when it's presented: that's copied from the last one's image
static ID3D11Texture2D* window_image = nullptr; // the one that's next
static IDXGISwapChain1* takes_parts = nullptr;  // the window's swapchain, when it works like that
static bool blank = true;                       // nothing was drawn into the canvas yet
static bool all_of_it = true;                   // the next frame goes to the window as a whole, there's no telling what its image has

static bool create() { // the device
    using namespace celosia_win32;
    UINT flags = 0;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    D3D_FEATURE_LEVEL feature_level;
    const D3D_FEATURE_LEVEL feature_levels[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0, };
    const auto attempt = [&](D3D_DRIVER_TYPE driver_type) {
        return D3D11CreateDevice(nullptr, driver_type, nullptr, flags, feature_levels, 2, D3D11_SDK_VERSION, &d3d::device, &feature_level, &d3d::device_context);
    };

    HRESULT res = attempt(D3D_DRIVER_TYPE_HARDWARE);
    if (res == DXGI_ERROR_SDK_COMPONENT_MISSING) { // the debug layer isn't installed (windows optional feature "Graphics Tools")
        flags &= ~D3D11_CREATE_DEVICE_DEBUG;
        res = attempt(D3D_DRIVER_TYPE_HARDWARE);
    }
    if (res == DXGI_ERROR_UNSUPPORTED) // Try high-performance WARP software driver if hardware is not available.
        res = attempt(D3D_DRIVER_TYPE_WARP);
    if (res != S_OK)
        return false;
#ifdef _DEBUG
    d3d::device->QueryInterface(IID_PPV_ARGS(&info_queue)); // stays null without the debug layer
#endif
    return true;
}

bool celosia_win32::d3d::create_canvas(t_vec2 size) {
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)size.x;
    desc.Height = (UINT)size.y;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; // like the swapchain's
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    blank = all_of_it = true;
    return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &canvas)) && SUCCEEDED(device->CreateRenderTargetView(canvas, nullptr, &canvas_view));
}

// a frame's time on the gpu comes in a few frames later, so several are on their way at once
namespace {
    struct t_timer { ID3D11Query* disjoint = nullptr, *start = nullptr, *end = nullptr; bool running = false; };
}
static t_timer timers[4]; // the window's
static int timer = 0;

void celosia_win32::d3d::begin_timer() {
    timer = (timer + 1) % count(timers);
    t_timer& t = timers[timer];
    if (!t.disjoint) {
        const D3D11_QUERY_DESC disjoint = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }, timestamp = { D3D11_QUERY_TIMESTAMP, 0 };
        if (FAILED(device->CreateQuery(&disjoint, &t.disjoint)) || FAILED(device->CreateQuery(&timestamp, &t.start)) || FAILED(device->CreateQuery(&timestamp, &t.end)))
            return;
    }
    if (t.running) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT frequency;
        UINT64 start, end;
        const auto wait = [](ID3D11Query* query, void* out, UINT size) {
            HRESULT res;
            while ((res = device_context->GetData(query, out, size, 0)) == S_FALSE)
                Sleep(0);
            return res == S_OK;
        };
        if (wait(t.disjoint, &frequency, sizeof(frequency)) && wait(t.start, &start, sizeof(start)) && wait(t.end, &end, sizeof(end)) && !frequency.Disjoint)
            celosia::platform::frame_stats.gpu_ms = (float)((double)(end - start) * 1000.0 / (double)frequency.Frequency);
    }
    device_context->Begin(t.disjoint);
    device_context->End(t.start);
    t.running = true;
}

void celosia_win32::d3d::end_timer() {
    t_timer& t = timers[timer];
    if (!t.running)
        return;
    device_context->End(t.end);
    device_context->End(t.disjoint);
}

static t_vec2 size_of(ID3D11Texture2D* texture) {
    D3D11_TEXTURE2D_DESC desc;
    texture->GetDesc(&desc);
    return t_vec2((float)desc.Width, (float)desc.Height);
}

static bool fit_canvas() { // to the window's images
    return SUCCEEDED(celosia_win32::d3d::swapchain->GetBuffer(0, IID_PPV_ARGS(&window_image))) && celosia_win32::d3d::create_canvas(size_of(window_image));
}

static void destroy_canvas() {
    release(window_image);
    release(celosia_win32::d3d::canvas_view);
    release(celosia_win32::d3d::canvas);
}

void celosia_win32::d3d::resize(t_vec2 size) {
    DXGI_SWAP_CHAIN_DESC desc;
    if (!swapchain || size.x <= 0.f || size.y <= 0.f || FAILED(swapchain->GetDesc(&desc)) || (desc.BufferDesc.Width == (UINT)size.x && desc.BufferDesc.Height == (UINT)size.y))
        return;
    destroy_canvas(); // nothing may hold on to the window's images
    if (FAILED(swapchain->ResizeBuffers(0, (UINT)size.x, (UINT)size.y, DXGI_FORMAT_UNKNOWN, desc.Flags)))
        std::cerr << "[d3d11] the swapchain couldn't be resized to " << size.x << "x" << size.y << std::endl;
    if (!fit_canvas())
        celosia::platform::lose_device("the window's frames couldn't be resized");
    celosia::ui::redraw();
}

// the windows' frames go through directcomposition, the newer way of showing them (flip) can't be see-through otherwise
static IDCompositionDevice* composition = nullptr;
// of the window that's being worked with
static IDCompositionTarget* composition_target = nullptr;
static IDCompositionVisual* composition_visual = nullptr;
static HANDLE frame_shown = nullptr; // counts the frames that made room for another one
static int frames_waiting = 0;       // what it's still to be waited for
static std::chrono::steady_clock::time_point presented_at;

namespace {
    struct t_dxgi { // what's behind the device. windows 7 only has the first factory
        IDXGIDevice1* device = nullptr;
        IDXGIAdapter* adapter = nullptr;
        IDXGIFactory* factory = nullptr;
        IDXGIFactory2* factory2 = nullptr;
        t_dxgi() {
            if (FAILED(celosia_win32::d3d::device->QueryInterface(IID_PPV_ARGS(&device))) || FAILED(device->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
                return;
            factory->QueryInterface(IID_PPV_ARGS(&factory2));
        }
        ~t_dxgi() {
            release(factory2);
            release(factory);
            release(adapter);
            release(device);
        }
        t_dxgi(const t_dxgi&) = delete;
        t_dxgi& operator=(const t_dxgi&) = delete;
    };
}

bool celosia_win32::d3d::create_device(bool compose) {
    if (!create())
        return false;
    const t_dxgi dxgi;
    if (compose && dxgi.factory2 && FAILED(DCompositionCreateDevice(dxgi.device, IID_PPV_ARGS(&composition))))
        composition = nullptr; // wine has none
    DXGI_ADAPTER_DESC card;
    if (char name[256]; dxgi.adapter && SUCCEEDED(dxgi.adapter->GetDesc(&card)) && WideCharToMultiByte(CP_UTF8, 0, card.Description, -1, name, sizeof(name), nullptr, nullptr))
        celosia::platform::gpu_name = name;
    return true;
}

bool celosia_win32::d3d::composed() { return composition != nullptr; }

static bool create_composed(t_vec2 size) {
    using namespace celosia_win32;
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = (UINT)larger(size.x, 1.f);
    desc.Height = (UINT)larger(size.y, 1.f);
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = celosia::platform::low_latency ? 2 : 3;
    desc.Scaling = DXGI_SCALING_STRETCH; // the only one there is for composition
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    desc.Flags = celosia::platform::low_latency ? DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT : 0;
    const t_dxgi dxgi;
    IDXGISwapChain1* created = nullptr;
    if (FAILED(dxgi.factory2->CreateSwapChainForComposition(dxgi.device, &desc, nullptr, &created)))
        return false;
    d3d::swapchain = takes_parts = created;
    if (FAILED(composition->CreateVisual(&composition_visual)) || FAILED(composition_visual->SetContent(created)))
        return false;
    if (IDXGISwapChain2* waitable = nullptr; celosia::platform::low_latency && SUCCEEDED(created->QueryInterface(IID_PPV_ARGS(&waitable)))) {
        waitable->SetMaximumFrameLatency(1);
        frame_shown = waitable->GetFrameLatencyWaitableObject();
        frames_waiting = 1; // it starts with room for one
        waitable->Release();
    }
    return true;
}

bool celosia_win32::d3d::create_frames(t_vec2 size) {
    if (!composition || create_composed(size)) // the older ones need the window, show_frames() makes them
        return true;
    destroy_frames();
    if (celosia::platform::on_screen()) // the others go through it
        return false;
    release(composition);
    return true;
}

static bool create_older(HWND hwnd) {
    using namespace celosia_win32;
    DXGI_SWAP_CHAIN_DESC desc = {};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = hwnd;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const t_dxgi dxgi;
    if (!dxgi.factory || FAILED(dxgi.factory->CreateSwapChain(d3d::device, &desc, &d3d::swapchain)))
        return false;
    if (celosia::platform::low_latency)
        dxgi.device->SetMaximumFrameLatency(1);
    return true;
}

bool celosia_win32::d3d::show_frames(HWND hwnd) {
    if (!composition)
        return create_older(hwnd) && fit_canvas();
    return SUCCEEDED(composition->CreateTargetForHwnd(hwnd, TRUE, &composition_target)) && SUCCEEDED(composition_target->SetRoot(composition_visual)) && SUCCEEDED(composition->Commit()) && fit_canvas();
}

bool celosia_win32::d3d::ready(float seconds) {
    const float longest = 0.1f; // a window that's covered may never show its frame, events still have to be handled
    const float left = longest - std::chrono::duration<float>(std::chrono::steady_clock::now() - presented_at).count();
    while (frame_shown && frames_waiting > 0) {
        if (!wait(frame_shown, clamp(seconds, 0.f, larger(left, 0.f)), false))
            return left <= 0.f || celosia::platform::device_lost;
        frames_waiting--;
    }
    return true;
}

void celosia_win32::d3d::begin_frame() {
    using namespace celosia::core;
    changes::t_region changed = changes::to_draw();
    changed.whole |= std::exchange(blank, false);
    drawing::plan(draw_data(), changed);

    const float nothing[4] = {};
    device_context->OMSetRenderTargets(1, &canvas_view, nullptr);
    if (drawing::region.whole)
        device_context->ClearRenderTargetView(canvas_view, nothing);
    else
        effect_renderer::clear(drawing::to_clear);
}

celosia::core::changes::t_region celosia_win32::d3d::copy_frame() {
    celosia::core::changes::t_region changed = celosia::core::changes::to_draw();
    changed.clip(t_rect(t_vec2(0.f, 0.f), size_of(canvas)));
    if (all_of_it || changed.whole || changed.empty() || !takes_parts) { // empty: it's the same frame once more
        changed.clear();
        device_context->CopyResource(window_image, canvas);
    }
    for (int i = 0; i < changed.count; i++) {
        const t_rect& part = changed.rects[i];
        const D3D11_BOX box = { (UINT)part.min.x, (UINT)part.min.y, 0, (UINT)part.max.x, (UINT)part.max.y, 1 };
        device_context->CopySubresourceRegion(window_image, 0, box.left, box.top, 0, canvas, 0, &box);
    }
    return changed;
}

void celosia_win32::d3d::present(const celosia::core::changes::t_region& changed) { // with vsync
    RECT rects[celosia::core::changes::t_region::most];
    for (int i = 0; i < changed.count; i++)
        rects[i] = { (LONG)changed.rects[i].min.x, (LONG)changed.rects[i].min.y, (LONG)changed.rects[i].max.x, (LONG)changed.rects[i].max.y };
    DXGI_PRESENT_PARAMETERS parts = { (UINT)changed.count, changed.count > 0 ? rects : nullptr }; // without any it's all new
    const HRESULT res = takes_parts ? takes_parts->Present1(1, 0, &parts) : swapchain->Present(1, 0);
    if (res == DXGI_ERROR_DEVICE_REMOVED || res == DXGI_ERROR_DEVICE_RESET)
        celosia::platform::lose_device("the gpu's driver says so");
    all_of_it = res != S_OK; // it may not have been shown
    frames_waiting++;
    presented_at = std::chrono::steady_clock::now();
}

void celosia_win32::d3d::finish() {
    const D3D11_QUERY_DESC desc = { D3D11_QUERY_EVENT, 0 };
    ID3D11Query* query = nullptr;
    if (FAILED(device->CreateQuery(&desc, &query)))
        return;
    device_context->End(query);
    while (device_context->GetData(query, nullptr, 0, 0) == S_FALSE)
        Sleep(0);
    query->Release();
}

void celosia_win32::d3d::look_for_loss() {
    if (FAILED(device->GetDeviceRemovedReason()))
        celosia::platform::lose_device("the gpu's driver says so");
}

void celosia_win32::d3d::destroy_frames() {
    for (t_timer& t : timers) {
        release(t.disjoint);
        release(t.start);
        release(t.end);
        t.running = false;
    }
    if (frame_shown)
        CloseHandle(frame_shown);
    frame_shown = nullptr;
    frames_waiting = 0;
    if (device_context)
        device_context->OMSetRenderTargets(0, nullptr, nullptr); // it would keep them alive
    destroy_canvas();
    release(composition_target);
    release(composition_visual);
    release(swapchain);
    takes_parts = nullptr;
    if (device_context)
        device_context->Flush(); // what's released only goes with the next commands
}

void celosia_win32::d3d::destroy_device() { // once the windows' frames are gone
    release(composition);
    release(device_context);
#ifdef _DEBUG
    ID3D11Debug* debug = nullptr; // lists whatever is still alive besides the device itself, i.e. leaks
    if (device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&debug)))) {
        debug->ReportLiveDeviceObjects(D3D11_RLDO_SUMMARY | D3D11_RLDO_IGNORE_INTERNAL);
        debug->Release();
    }
    report_debug_messages();
    release(info_queue);
#endif
    release(device);
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, celosia_win32::d3d::swapchain, celosia_win32::d3d::canvas, celosia_win32::d3d::canvas_view, window_image, takes_parts, blank, all_of_it, composition_target, composition_visual, frame_shown, frames_waiting, presented_at, timers, timer);
