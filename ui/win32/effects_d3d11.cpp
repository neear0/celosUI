#include "../win32/ui_win32.h"

// d3d11 side of celosia::effects: every effect is a pixel shader that the draw list callback swaps in,
// ImGui's vertex shader, input layout and blending stay as they are (except for those reading the backdrop, which don't blend)

static std::vector<ID3D11PixelShader*> shaders; // by t_shader::index
static ID3D11Buffer* constant_buffer = nullptr;
static ID3D11SamplerState* clamp_sampler = nullptr; // the blur reads near the frame's edges, ImGui's sampler wraps around
static ID3D11BlendState* no_blend = nullptr;        // the blur works out the final pixel itself, see blur.hlsl
static ID3D11Texture2D* backdrop = nullptr;           // copy of the back buffer the blur reads from
static ID3D11ShaderResourceView* backdrop_view = nullptr;

bool celosia_win32::effect_renderer::create() {
    for (const celosia::effects::t_shader* shader : celosia::effects::all()) {
        ID3D11PixelShader* made = nullptr;
        if (FAILED(d3d::device->CreatePixelShader(shader->code, shader->size, nullptr, &made)))
            return false;
        shaders.push_back(made);
    }

    D3D11_BUFFER_DESC buffer = {};
    buffer.ByteWidth = celosia::effects::t_fill::max_floats * sizeof(float);
    buffer.Usage = D3D11_USAGE_DYNAMIC;
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(d3d::device->CreateBuffer(&buffer, nullptr, &constant_buffer)))
        return false;

    D3D11_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(d3d::device->CreateSamplerState(&sampler, &clamp_sampler)))
        return false;

    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0].BlendEnable = FALSE;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(d3d::device->CreateBlendState(&blend, &no_blend)))
        return false;

    update_backdrop(); // without it the blur draws a plain panel, see backdrop_texture()
    return true;
}

void celosia_win32::effect_renderer::update_backdrop() {
    ID3D11Resource* back_buffer = nullptr; // the swapchain's, or the texture drawn into off-screen
    d3d::render_target_view->GetResource(&back_buffer);
    D3D11_TEXTURE2D_DESC desc;
    ((ID3D11Texture2D*)back_buffer)->GetDesc(&desc);
    back_buffer->Release();

    if (backdrop) {
        D3D11_TEXTURE2D_DESC current;
        backdrop->GetDesc(&current);
        if (current.Width == desc.Width && current.Height == desc.Height && current.Format == desc.Format)
            return;
        backdrop_view->Release(); backdrop_view = nullptr;
        backdrop->Release(); backdrop = nullptr;
    }

    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;
    if (FAILED(d3d::device->CreateTexture2D(&desc, nullptr, &backdrop)))
        return;
    if (FAILED(d3d::device->CreateShaderResourceView(backdrop, nullptr, &backdrop_view))) {
        backdrop->Release();
        backdrop = nullptr;
    }
}

void celosia_win32::effect_renderer::destroy() {
    for (ID3D11PixelShader* shader : shaders)
        shader->Release();
    shaders.clear();
    if (constant_buffer) { constant_buffer->Release(); constant_buffer = nullptr; }
    if (clamp_sampler) { clamp_sampler->Release(); clamp_sampler = nullptr; }
    if (no_blend) { no_blend->Release(); no_blend = nullptr; }
    if (backdrop_view) { backdrop_view->Release(); backdrop_view = nullptr; }
    if (backdrop) { backdrop->Release(); backdrop = nullptr; }
}

static void copy_frame(const ImRect& area) { // what's been drawn so far, for the blur to read
    const D3D11_BOX box = { (UINT)area.Min.x, (UINT)area.Min.y, 0, (UINT)area.Max.x, (UINT)area.Max.y, 1 };
    ID3D11Resource* back_buffer = nullptr;
    celosia_win32::d3d::render_target_view->GetResource(&back_buffer);
    celosia_win32::d3d::device_context->CopySubresourceRegion(backdrop, 0, box.left, box.top, 0, back_buffer, 0, &box);
    back_buffer->Release();
    celosia::platform::frame_stats.copied_pixels += (int)((box.right - box.left) * (box.bottom - box.top));
}

static void bind(const celosia::effects::t_command& effect) {
    ID3D11DeviceContext* context = celosia_win32::d3d::device_context;
    if (effect.shader->uses & celosia::effects::uses_backdrop) {
        if (effect.copy.GetWidth() > 0.f && effect.copy.GetHeight() > 0.f)
            copy_frame(effect.copy);
        context->PSSetSamplers(0, 1, &clamp_sampler); // ImGui puts its own sampler and blending back when the effect ends
        context->OMSetBlendState(no_blend, nullptr, 0xffffffff);
    }

    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(context->Map(constant_buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        memcpy(mapped.pData, &celosia::effects::constants[effect.first], effect.floats * sizeof(float));
        context->Unmap(constant_buffer, 0);
    }
    context->PSSetConstantBuffers(0, 1, &constant_buffer);
    context->PSSetShader(shaders[effect.shader->index], nullptr, 0);
}

bool celosia::platform::replace_shader(const effects::t_shader& shader, const void* code, size_t size) {
    ID3D11PixelShader* made = nullptr;
    if (!celosia_win32::d3d::device || (size_t)shader.index >= shaders.size() || FAILED(celosia_win32::d3d::device->CreatePixelShader(code, size, nullptr, &made)))
        return false;
    shaders[shader.index]->Release();
    shaders[shader.index] = made;
    return true;
}

void celosia::platform::draw_effect(const ImDrawList*, const ImDrawCmd* command) {
    bind(effects::commands[(size_t)(intptr_t)command->UserCallbackData]);
}

ImTextureID celosia::platform::backdrop_texture() {
    return (ImTextureID)backdrop_view;
}
