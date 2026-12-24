#include "../win32/ui_win32.h"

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

template<class T> static void release(T*& object) {
    if (object)
        object->Release();
    object = nullptr;
}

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

bool celosia_win32::d3d::create_offscreen_device(int width, int height) {
    if (!create())
        return false;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)width;
    desc.Height = (UINT)height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; // like the swapchain's
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Texture2D* target = nullptr;
    if (FAILED(d3d::device->CreateTexture2D(&desc, nullptr, &target)))
        return false;
    const HRESULT res = d3d::device->CreateRenderTargetView(target, nullptr, &d3d::render_target_view);
    target->Release(); // the view keeps it alive
    return SUCCEEDED(res);
}

// a frame's time on the gpu comes in a few frames later, so several are on their way at once
struct t_timer { ID3D11Query* disjoint = nullptr, *start = nullptr, *end = nullptr; bool running = false; };
static t_timer timers[4];
static int timer = 0;

void celosia_win32::d3d::begin_timer() {
    timer = (timer + 1) % IM_ARRAYSIZE(timers);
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

static bool create_view() { // of the swapchain's image
    using namespace celosia_win32;
    ID3D11Texture2D* back_buffer = nullptr;
    if (FAILED(d3d::swapchain->GetBuffer(0, IID_PPV_ARGS(&back_buffer))))
        return false;
    const HRESULT res = d3d::device->CreateRenderTargetView(back_buffer, nullptr, &d3d::render_target_view);
    back_buffer->Release();
    return SUCCEEDED(res);
}

void celosia_win32::d3d::resize(ImVec2 size) {
    DXGI_SWAP_CHAIN_DESC desc;
    if (!swapchain || size.x <= 0.f || size.y <= 0.f || FAILED(swapchain->GetDesc(&desc)) || (desc.BufferDesc.Width == (UINT)size.x && desc.BufferDesc.Height == (UINT)size.y))
        return;
    device_context->OMSetRenderTargets(0, nullptr, nullptr); // nothing may hold on to the old one
    release(render_target_view);
    if (FAILED(swapchain->ResizeBuffers(0, (UINT)size.x, (UINT)size.y, DXGI_FORMAT_UNKNOWN, desc.Flags)))
        std::cerr << "[d3d11] the swapchain couldn't be resized to " << size.x << "x" << size.y << std::endl;
    if (!create_view())
        celosia::platform::lose_device("the window's frames couldn't be resized");
    celosia::ui::redraw();
}

// the window's frames go through directcomposition, the newer way of showing them (flip) can't be see-through otherwise
static IDCompositionDevice* composition = nullptr;
static IDCompositionTarget* composition_target = nullptr;
static IDCompositionVisual* composition_visual = nullptr;
static HANDLE frame_shown = nullptr; // counts the frames that made room for another one
static int frames_waiting = 0;       // what it's still to be waited for

static bool create_composed(IDXGIDevice1* dxgi, IDXGIFactory2* factory, ImVec2 size) {
    using namespace celosia_win32;
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = (UINT)ImMax(size.x, 1.f);
    desc.Height = (UINT)ImMax(size.y, 1.f);
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = celosia::platform::low_latency ? 2 : 3;
    desc.Scaling = DXGI_SCALING_STRETCH; // the only one there is for composition
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    desc.Flags = celosia::platform::low_latency ? DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT : 0;
    IDXGISwapChain1* created = nullptr;
    if (FAILED(factory->CreateSwapChainForComposition(dxgi, &desc, nullptr, &created)))
        return false;
    d3d::swapchain = created;
    if (FAILED(DCompositionCreateDevice(dxgi, IID_PPV_ARGS(&composition))) || FAILED(composition->CreateVisual(&composition_visual)) || FAILED(composition_visual->SetContent(created)))
        return false;
    if (IDXGISwapChain2* waitable = nullptr; celosia::platform::low_latency && SUCCEEDED(created->QueryInterface(IID_PPV_ARGS(&waitable)))) {
        waitable->SetMaximumFrameLatency(1);
        frame_shown = waitable->GetFrameLatencyWaitableObject();
        frames_waiting = 1; // it starts with room for one
        waitable->Release();
    }
    return true;
}

static void destroy_swapchain() {
    if (frame_shown)
        CloseHandle(frame_shown);
    frame_shown = nullptr;
    release(composition_target);
    release(composition_visual);
    release(composition);
    release(celosia_win32::d3d::swapchain);
    frames_waiting = 0;
}

bool celosia_win32::d3d::create_device(ImVec2 size) {
    if (!create())
        return false;
    IDXGIDevice1* dxgi = nullptr;
    IDXGIAdapter* adapter = nullptr;
    IDXGIFactory2* factory = nullptr;
    if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dxgi))) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&factory))) && !create_composed(dxgi, factory, size))
        destroy_swapchain(); // create_swapchain() makes the older one, wine has no directcomposition
    release(factory);
    release(adapter);
    release(dxgi);
    return true;
}

bool celosia_win32::d3d::composed() { return composition != nullptr; }

static bool create_older_swapchain(HWND hwnd) {
    using namespace celosia_win32;
    DXGI_SWAP_CHAIN_DESC desc = {};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = hwnd;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    IDXGIDevice1* dxgi = nullptr;
    IDXGIAdapter* adapter = nullptr;
    IDXGIFactory* factory = nullptr;
    const bool ok = SUCCEEDED(d3d::device->QueryInterface(IID_PPV_ARGS(&dxgi))) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->CreateSwapChain(d3d::device, &desc, &d3d::swapchain));
    if (ok && celosia::platform::low_latency)
        dxgi->SetMaximumFrameLatency(1);
    release(factory);
    release(adapter);
    release(dxgi);
    return ok;
}

bool celosia_win32::d3d::create_swapchain(HWND hwnd) {
    if (!composed())
        return create_older_swapchain(hwnd) && create_view();
    return SUCCEEDED(composition->CreateTargetForHwnd(hwnd, TRUE, &composition_target)) && SUCCEEDED(composition_target->SetRoot(composition_visual)) && SUCCEEDED(composition->Commit()) && create_view();
}

void celosia_win32::d3d::wait_until_ready() {
    const DWORD longest = 100; // milliseconds, events still have to be handled if a frame never shows
    while (frame_shown && frames_waiting > 0 && WaitForSingleObjectEx(frame_shown, longest, FALSE) == WAIT_OBJECT_0)
        frames_waiting--;
}

void celosia_win32::d3d::present() {
    const HRESULT res = swapchain->Present(1, 0); // with vsync
    if (res == DXGI_ERROR_DEVICE_REMOVED || res == DXGI_ERROR_DEVICE_RESET)
        celosia::platform::lose_device("the gpu's driver says so");
    frames_waiting++;
}

void celosia_win32::d3d::look_for_loss() {
    if (FAILED(device->GetDeviceRemovedReason()))
        celosia::platform::lose_device("the gpu's driver says so");
}

void celosia_win32::d3d::destroy_device() {
    for (t_timer& t : timers) {
        for (ID3D11Query* query : { t.disjoint, t.start, t.end })
            if (query)
                query->Release();
        t = {};
    }
    if (d3d::render_target_view) { d3d::render_target_view->Release(); d3d::render_target_view = nullptr; }
    destroy_swapchain();
    if (d3d::device_context) { d3d::device_context->Release(); d3d::device_context = nullptr; }
#ifdef _DEBUG
    ID3D11Debug* debug = nullptr; // lists whatever is still alive besides the device itself, i.e. leaks
    if (d3d::device && SUCCEEDED(d3d::device->QueryInterface(IID_PPV_ARGS(&debug)))) {
        debug->ReportLiveDeviceObjects(D3D11_RLDO_SUMMARY | D3D11_RLDO_IGNORE_INTERNAL);
        debug->Release();
    }
    report_debug_messages();
    if (info_queue) { info_queue->Release(); info_queue = nullptr; }
#endif
    if (d3d::device) { d3d::device->Release(); d3d::device = nullptr; }
}
