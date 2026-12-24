#include "../win32/ui_win32.h"
#include "../resources/loading.h"
#include "shaders/clear_dxbc.h"
#include "shaders/cover_dxbc.h"
#include "shaders/halve_dxbc.h"
#include "shaders/soften_dxbc.h"

// d3d11 side of celosia::effects: every effect is a pixel shader that the draw list callback swaps in,
// ImGui's vertex shader, input layout and blending stay as they are (except for those reading the backdrop, which don't blend)

static std::vector<celosia::t_loading<ID3D11PixelShader*>> shaders; // by t_shader::index, made while the app starts. some drivers take long for one they don't know yet
static ID3D11Buffer* constant_buffer = nullptr;
static ID3D11Buffer* batch_buffer = nullptr;       // for the effects drawn along with everything else, see effects::batch
static ID3D11SamplerState* clamp_sampler = nullptr; // the blur reads the backdrop's smaller levels, ImGui's sampler only the first
static ID3D11BlendState* no_blend = nullptr;        // the blur works out the final pixel itself, see blur.hlsl
static ID3D11VertexShader* cover = nullptr;
static ID3D11PixelShader* halve = nullptr;
static ID3D11PixelShader* soften = nullptr;
static ID3D11PixelShader* nothing = nullptr;
static ID3D11RasterizerState* cut_out = nullptr;    // only draws inside of the scissor rectangle

// of the window that's being worked with
static ID3D11Texture2D* backdrop = nullptr;           // copy of the back buffer the blur reads from
static ID3D11ShaderResourceView* backdrop_view = nullptr;
namespace {
    struct t_level { // of the backdrop, the blur draws into the smaller ones. see core::drawing::passes()
        ID3D11ShaderResourceView* view = nullptr;
        ID3D11RenderTargetView* target = nullptr;
        int width = 0, height = 0;
    };
}
static std::vector<t_level> levels;

void celosia_win32::effect_renderer::destroy_backdrop() {
    for (t_level& level : levels) {
        if (level.view) level.view->Release();
        if (level.target) level.target->Release();
    }
    levels.clear();
    celosia::core::changes::lost.clear(); // everything that was in it
    if (backdrop_view) { backdrop_view->Release(); backdrop_view = nullptr; }
    if (backdrop) { backdrop->Release(); backdrop = nullptr; }
}

static ID3D11PixelShader* make_shader(const void* code, size_t size) {
    ID3D11PixelShader* made = nullptr;
    celosia_win32::d3d::device->CreatePixelShader(code, size, nullptr, &made);
    return made;
}

bool celosia_win32::effect_renderer::create() {
    for (const celosia::effects::t_shader* shader : celosia::effects::all())
        shaders.emplace_back([shader] { return make_shader(shader->code, shader->size); });
    if (FAILED(d3d::device->CreateVertexShader(cover_dxbc, sizeof(cover_dxbc), nullptr, &cover)) ||
        FAILED(d3d::device->CreatePixelShader(halve_dxbc, sizeof(halve_dxbc), nullptr, &halve)) ||
        FAILED(d3d::device->CreatePixelShader(soften_dxbc, sizeof(soften_dxbc), nullptr, &soften)) ||
        FAILED(d3d::device->CreatePixelShader(clear_dxbc, sizeof(clear_dxbc), nullptr, &nothing)))
        return false;

    D3D11_BUFFER_DESC buffer = {};
    buffer.ByteWidth = celosia::effects::t_fill::max_floats * sizeof(float);
    buffer.Usage = D3D11_USAGE_DYNAMIC;
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(d3d::device->CreateBuffer(&buffer, nullptr, &constant_buffer)))
        return false;

    buffer.ByteWidth = celosia::effects::max_batched * sizeof(celosia::effects::t_batched);
    if (FAILED(d3d::device->CreateBuffer(&buffer, nullptr, &batch_buffer)))
        return false;

    D3D11_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(d3d::device->CreateSamplerState(&sampler, &clamp_sampler)))
        return false;

    D3D11_RASTERIZER_DESC raster = {};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.ScissorEnable = TRUE;
    raster.DepthClipEnable = TRUE;
    if (FAILED(d3d::device->CreateRasterizerState(&raster, &cut_out)))
        return false;

    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0].BlendEnable = FALSE;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    return SUCCEEDED(d3d::device->CreateBlendState(&blend, &no_blend));
}

void celosia_win32::effect_renderer::update_backdrop() { // without it the blur draws a plain panel, see backdrop_texture()
    if (!d3d::render_target_view)
        return;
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
        destroy_backdrop();
    }

    desc.MipLevels = (UINT)celosia::effects::backdrop_levels((int)desc.Width, (int)desc.Height);
    desc.ArraySize = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;
    if (FAILED(d3d::device->CreateTexture2D(&desc, nullptr, &backdrop)))
        return;
    if (FAILED(d3d::device->CreateShaderResourceView(backdrop, nullptr, &backdrop_view))) {
        destroy_backdrop();
        return;
    }
    levels.resize(desc.MipLevels);
    for (UINT i = 0; i < desc.MipLevels; i++) {
        t_level& level = levels[i];
        level.width = (int)(desc.Width >> i);
        level.height = (int)(desc.Height >> i);
        D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
        view.Format = desc.Format;
        view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        view.Texture2D.MostDetailedMip = i;
        view.Texture2D.MipLevels = 1;
        D3D11_RENDER_TARGET_VIEW_DESC target = {};
        target.Format = desc.Format;
        target.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        target.Texture2D.MipSlice = i;
        if (FAILED(d3d::device->CreateShaderResourceView(backdrop, &view, &level.view)) || FAILED(d3d::device->CreateRenderTargetView(backdrop, &target, &level.target))) {
            destroy_backdrop();
            return;
        }
    }
}

void celosia_win32::effect_renderer::destroy() {
    for (celosia::t_loading<ID3D11PixelShader*>& shader : shaders)
        shader.stop(); // no thread should begin with another one while the first ones are waited for
    for (celosia::t_loading<ID3D11PixelShader*>& shader : shaders)
        if (shader.get()) shader.get()->Release();
    shaders.clear();
    if (constant_buffer) { constant_buffer->Release(); constant_buffer = nullptr; }
    if (batch_buffer) { batch_buffer->Release(); batch_buffer = nullptr; }
    if (clamp_sampler) { clamp_sampler->Release(); clamp_sampler = nullptr; }
    if (no_blend) { no_blend->Release(); no_blend = nullptr; }
    if (cover) { cover->Release(); cover = nullptr; }
    if (halve) { halve->Release(); halve = nullptr; }
    if (soften) { soften->Release(); soften = nullptr; }
    if (nothing) { nothing->Release(); nothing = nullptr; }
    if (cut_out) { cut_out->Release(); cut_out = nullptr; }
}

void celosia_win32::effect_renderer::upload_batch() {
    using celosia::effects::batch;
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (!batch.empty() && SUCCEEDED(d3d::device_context->Map(batch_buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        memcpy(mapped.pData, batch.data(), batch.size() * sizeof(batch[0]));
        d3d::device_context->Unmap(batch_buffer, 0);
    }
    d3d::device_context->PSSetConstantBuffers(1, 1, &batch_buffer); // nothing else uses 1, it stays
}

static D3D11_RECT to_d3d(const ImRect& rect) { return { (LONG)rect.Min.x, (LONG)rect.Min.y, (LONG)rect.Max.x, (LONG)rect.Max.y }; }

static void cover_parts(const celosia::core::changes::t_region& parts, ImVec2 size, ID3D11PixelShader* shader) { // of a target that big. cover.hlsl is set
    ID3D11DeviceContext* context = celosia_win32::d3d::device_context;
    const D3D11_VIEWPORT whole = { 0.f, 0.f, size.x, size.y, 0.f, 1.f };
    context->RSSetViewports(1, &whole);
    context->PSSetShader(shader, nullptr, 0);
    for (int i = 0; i < parts.count; i++) {
        const D3D11_RECT part = to_d3d(parts.rects[i]);
        context->RSSetScissorRects(1, &part);
        context->Draw(3, 0);
    }
}

void celosia_win32::effect_renderer::clear(const celosia::core::changes::t_region& parts) {
    ID3D11DeviceContext* context = d3d::device_context;
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(cover, nullptr, 0);
    context->RSSetState(cut_out);
    context->OMSetBlendState(no_blend, nullptr, 0xffffffff);
    cover_parts(parts, parts.bounds().Max, nothing);
}

static void copy_frame(const celosia::core::drawing::t_copy& copy) { // what's been drawn so far, for the blur to read
    ID3D11Resource* back_buffer = nullptr;
    celosia_win32::d3d::render_target_view->GetResource(&back_buffer);
    for (int i = 0; i < copy.parts.count; i++) {
        const D3D11_RECT part = to_d3d(copy.parts.rects[i]);
        const D3D11_BOX box = { (UINT)part.left, (UINT)part.top, 0, (UINT)part.right, (UINT)part.bottom, 1 };
        celosia_win32::d3d::device_context->CopySubresourceRegion(backdrop, 0, box.left, box.top, 0, back_buffer, 0, &box);
    }
    back_buffer->Release();
    celosia::platform::frame_stats.copied_pixels += (int)copy.parts.pixels();
}

static void upload_constants(const celosia::effects::t_command& effect) {
    ID3D11DeviceContext* context = celosia_win32::d3d::device_context;
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(context->Map(constant_buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        memcpy(mapped.pData, &celosia::effects::constants[effect.first], effect.floats * sizeof(float));
        context->Unmap(constant_buffer, 0);
    }
    context->PSSetConstantBuffers(0, 1, &constant_buffer);
}

static void blur_backdrop(const celosia::core::drawing::t_copy& copy) { // after it, into the smaller levels
    celosia::core::drawing::t_pass passes[4];
    const int count = levels.empty() ? 0 : celosia::core::drawing::passes(copy, levels[0].width, levels[0].height, passes);
    if (count == 0)
        return;
    ID3D11DeviceContext* context = celosia_win32::d3d::device_context;
    D3D11_VIEWPORT viewport; // all of what's changed here and not set for every draw is put back after it
    UINT viewports = 1;
    context->RSGetViewports(&viewports, &viewport);
    ID3D11VertexShader* vertex_shader = nullptr;
    context->VSGetShader(&vertex_shader, nullptr, nullptr);
    ID3D11InputLayout* layout = nullptr;
    context->IAGetInputLayout(&layout);

    context->VSSetShader(cover, nullptr, 0);
    context->IASetInputLayout(nullptr);
    upload_constants(celosia::effects::commands[copy.soften]);
    for (int i = 0; i < count; i++) {
        const celosia::core::drawing::t_pass& pass = passes[i];
        const t_level& level = levels[pass.level];
        ID3D11ShaderResourceView* none[1 + celosia::effects::max_textures] = {};
        context->PSSetShaderResources(0, IM_ARRAYSIZE(none), none); // one may still be the level that's drawn into now
        context->OMSetRenderTargets(1, &level.target, nullptr);
        context->PSSetShaderResources(0, 1, &levels[pass.level - 1].view);
        cover_parts(pass.parts, ImVec2((float)level.width, (float)level.height), pass.soften ? soften : halve);
    }

    context->OMSetRenderTargets(1, &celosia_win32::d3d::render_target_view, nullptr);
    context->RSSetViewports(1, &viewport);
    context->VSSetShader(vertex_shader, nullptr, 0);
    context->IASetInputLayout(layout);
    if (vertex_shader) vertex_shader->Release();
    if (layout) layout->Release();
}

static void bind(const celosia::effects::t_command& effect) {
    ID3D11DeviceContext* context = celosia_win32::d3d::device_context;
    if (effect.shader->uses & celosia::effects::uses_backdrop) {
        context->PSSetSamplers(0, 1, &clamp_sampler); // ImGui puts its own sampler and blending back when the effect ends
        context->OMSetBlendState(no_blend, nullptr, 0xffffffff);
        if (effect.copy >= 0) {
            const celosia::core::drawing::t_copy& copy = celosia::core::drawing::copies[effect.copy];
            copy_frame(copy);
            blur_backdrop(copy);
        }
    }
    ID3D11ShaderResourceView* textures[celosia::effects::max_textures] = {};
    for (int i = 0; i < celosia::effects::max_textures; i++)
        if (effect.textures[i])
            textures[i] = *(ID3D11ShaderResourceView**)effect.textures[i];
    context->PSSetShaderResources(1, celosia::effects::max_textures, textures);
    upload_constants(effect);
    ID3D11PixelShader* const shader = shaders[effect.shader->index].get();
    if (!shader) // it doesn't show then
        celosia_win32::d3d::look_for_loss();
    context->PSSetShader(shader, nullptr, 0);
}

bool celosia::platform::replace_shader(const effects::t_shader& shader, const void* code, size_t size) {
    ID3D11PixelShader* const made = (size_t)shader.index < shaders.size() ? make_shader(code, size) : nullptr;
    if (!made)
        return false;
    ID3D11PixelShader*& old = shaders[shader.index].get();
    if (old)
        old->Release();
    old = made;
    return true;
}

void celosia::platform::draw_effect(const ImDrawList*, const ImDrawCmd* command) {
    bind(effects::commands[(size_t)(intptr_t)command->UserCallbackData]);
}

ImTextureID celosia::platform::backdrop_texture() {
    return backdrop_view ? &backdrop_view : nullptr;
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, backdrop, backdrop_view, levels);
