#include "../win32/ui_win32.h"
#include "shaders/drawing_dxbc.h"
#include "shaders/drawing_mask_dxbc.h"
#include "shaders/place_dxbc.h"

// what draws the frames' draw lists. all windows share it, and nothing else draws with the device: what's set stays until it's
// something else's turn

struct t_placing { // place.hlsl's
    t_vec2 scale, offset;
};

static ID3D11VertexShader* place = nullptr;
static ID3D11InputLayout* layout = nullptr; // of a t_vertex
static ID3D11Buffer* placing = nullptr;
static ID3D11PixelShader* drawing = nullptr;
static ID3D11PixelShader* drawing_mask = nullptr; // for textures that only have an alpha
static ID3D11SamplerState* sampler = nullptr;
static ID3D11BlendState* blended = nullptr;
static ID3D11BlendState* replacing = nullptr;
static ID3D11RasterizerState* cut_out = nullptr; // only draws inside of the scissor rectangle
static ID3D11DepthStencilState* flat = nullptr;  // there's no depth

struct t_growing { // a buffer that's written anew for every frame
    ID3D11Buffer* buffer = nullptr;
    size_t size = 0; // in bytes
};
static t_growing vertices, indices;

static ID3D11Buffer* make_buffer(size_t size, UINT bind) {
    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = (UINT)size;
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = bind;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Buffer* made = nullptr;
    celosia_win32::d3d::device->CreateBuffer(&desc, nullptr, &made);
    return made;
}

ID3D11Buffer* celosia_win32::renderer::create_constants(size_t size) { return make_buffer(size, D3D11_BIND_CONSTANT_BUFFER); }

void* celosia_win32::renderer::begin_writing(ID3D11Buffer* buffer) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    return SUCCEEDED(d3d::device_context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) ? mapped.pData : nullptr;
}

bool celosia_win32::renderer::create() {
    ID3D11Device* const device = d3d::device;
    const D3D11_INPUT_ELEMENT_DESC parts[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, (UINT)offsetof(t_vertex, pos), D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, (UINT)offsetof(t_vertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, (UINT)offsetof(t_vertex, color), D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if (FAILED(device->CreateVertexShader(place_dxbc, sizeof(place_dxbc), nullptr, &place)) ||
        FAILED(device->CreateInputLayout(parts, (UINT)count(parts), place_dxbc, sizeof(place_dxbc), &layout)) ||
        FAILED(device->CreatePixelShader(drawing_dxbc, sizeof(drawing_dxbc), nullptr, &drawing)) ||
        FAILED(device->CreatePixelShader(drawing_mask_dxbc, sizeof(drawing_mask_dxbc), nullptr, &drawing_mask)))
        return false;
    placing = create_constants(sizeof(t_placing));

    D3D11_SAMPLER_DESC smooth = {};
    smooth.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    smooth.AddressU = smooth.AddressV = smooth.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smooth.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    smooth.MaxLOD = D3D11_FLOAT32_MAX; // the blur reads the backdrop's smaller levels, nothing else has any

    D3D11_BLEND_DESC blend = {};
    D3D11_RENDER_TARGET_BLEND_DESC& how = blend.RenderTarget[0];
    how.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (!placing || FAILED(device->CreateSamplerState(&smooth, &sampler)) || FAILED(device->CreateBlendState(&blend, &replacing)))
        return false;
    how.BlendEnable = TRUE;
    how.SrcBlend = D3D11_BLEND_SRC_ALPHA; // leaves pre-multiplied colors, which the window is shown with
    how.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    how.SrcBlendAlpha = D3D11_BLEND_ONE;
    how.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    how.BlendOp = how.BlendOpAlpha = D3D11_BLEND_OP_ADD;

    D3D11_RASTERIZER_DESC raster = {};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.ScissorEnable = TRUE;
    raster.DepthClipEnable = TRUE;

    D3D11_DEPTH_STENCIL_DESC depth = {};
    depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    depth.FrontFace = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS };
    depth.BackFace = depth.FrontFace;
    return SUCCEEDED(device->CreateBlendState(&blend, &blended)) && SUCCEEDED(device->CreateRasterizerState(&raster, &cut_out)) && SUCCEEDED(device->CreateDepthStencilState(&depth, &flat));
}

void celosia_win32::renderer::destroy() {
    if (d3d::device_context)
        d3d::device_context->ClearState(); // it would keep them alive
    release(place);
    release(layout);
    release(placing);
    release(drawing);
    release(drawing_mask);
    release(sampler);
    release(blended);
    release(replacing);
    release(cut_out);
    release(flat);
    release(vertices.buffer);
    release(indices.buffer);
    vertices.size = indices.size = 0;
}

void celosia_win32::renderer::blend(bool on) { d3d::device_context->OMSetBlendState(on ? blended : replacing, nullptr, 0xffffffff); }

bool celosia_win32::renderer::is_mask(ID3D11ShaderResourceView* view) {
    D3D11_SHADER_RESOURCE_VIEW_DESC desc;
    view->GetDesc(&desc);
    return desc.Format == DXGI_FORMAT_A8_UNORM;
}

void celosia_win32::renderer::cover_begins() {
    ID3D11DeviceContext* const context = d3d::device_context;
    context->IASetInputLayout(nullptr); // cover.hlsl makes up its vertices
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->RSSetState(cut_out);
    context->PSSetSamplers(0, 1, &sampler);
    blend(false);
}

void celosia_win32::renderer::set_viewport(t_vec2 size) {
    const D3D11_VIEWPORT viewport = { 0.f, 0.f, size.x, size.y, 0.f, 1.f };
    d3d::device_context->RSSetViewports(1, &viewport);
}

void celosia_win32::renderer::vertices_begin() {
    ID3D11DeviceContext* const context = d3d::device_context;
    context->OMSetRenderTargets(1, &d3d::canvas_view, nullptr);
    set_viewport(celosia::core::draw_data()->size);
    context->IASetInputLayout(layout);
    context->VSSetShader(place, nullptr, 0);
}

static void begin() { // all there is to set, an app's own drawing may have changed any of it
    ID3D11DeviceContext* const context = celosia_win32::d3d::device_context;
    celosia_win32::renderer::vertices_begin();
    const UINT stride = sizeof(t_vertex), offset = 0;
    context->IASetVertexBuffers(0, 1, &vertices.buffer, &stride, &offset);
    context->IASetIndexBuffer(indices.buffer, sizeof(t_index) == 2 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetConstantBuffers(0, 1, &placing);
    context->HSSetShader(nullptr, nullptr, 0);
    context->DSSetShader(nullptr, nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    context->RSSetState(cut_out);
    context->PSSetShader(drawing, nullptr, 0);
    context->PSSetSamplers(0, 1, &sampler);
    context->OMSetDepthStencilState(flat, 0);
    celosia_win32::renderer::blend(true);
}

static bool write(t_growing& to, UINT bind, size_t size, size_t room, const std::vector<t_drawlist*>& lists, const auto& part) { // one of each list's buffers, behind each other
    if (to.size < size || !to.buffer) {
        celosia_win32::release(to.buffer);
        to.buffer = make_buffer(size + room, bind); // so that a frame with a little more in it doesn't need another one
        to.size = to.buffer ? size + room : 0;
    }
    unsigned char* out = to.buffer ? (unsigned char*)celosia_win32::renderer::begin_writing(to.buffer) : nullptr;
    if (!out)
        return false;
    for (const t_drawlist* list : lists) {
        const auto& from = part(*list);
        const size_t bytes = from.size() * sizeof(*from.data());
        if (bytes > 0)
            memcpy(out, from.data(), bytes);
        out += bytes;
    }
    celosia_win32::d3d::device_context->Unmap(to.buffer, 0);
    return true;
}

bool celosia_win32::renderer::draw(const t_draw_data& data) {
    ID3D11DeviceContext* const context = d3d::device_context;
    if (data.size.x <= 0.f || data.size.y <= 0.f)
        return true;
    t_placing* const to = (t_placing*)begin_writing(placing);
    if (!to)
        return false;
    *to = { t_vec2(2.f / data.size.x, -2.f / data.size.y), t_vec2(-1.f, 1.f) };
    context->Unmap(placing, 0);
    if (!write(vertices, D3D11_BIND_VERTEX_BUFFER, data.vertices * sizeof(t_vertex), 5000 * sizeof(t_vertex), data.lists, [](const t_drawlist& list) -> const auto& { return list.vertices; }) ||
        !write(indices, D3D11_BIND_INDEX_BUFFER, data.indices * sizeof(t_index), 10000 * sizeof(t_index), data.lists, [](const t_drawlist& list) -> const auto& { return list.indices; }))
        return false;

    begin();
    bool effects_only = true; // since then
    bool ours = true, mask = false; // the shader is the renderer's, and which of the two
    ID3D11ShaderResourceView* bound = nullptr; // most steps have the texture of the one before
    for (const celosia::core::drawing::t_step& step : celosia::core::drawing::steps) {
        if (step.callback) {
            if (step.callback->callback != reset_drawing) {
                step.callback->callback(step.list, step.callback);
                effects_only &= step.callback->callback == celosia::platform::draw_effect;
                ours = false;
            }
            else if (effects_only) { // they only change these two
                context->PSSetShader(drawing, nullptr, 0);
                blend(true);
                ours = true;
                mask = false;
            }
            else {
                begin();
                effects_only = ours = true;
                mask = false;
            }
            bound = nullptr;
            continue;
        }
        const D3D11_RECT clip = { step.x, step.y, step.x + step.w, step.y + step.h };
        context->RSSetScissorRects(1, &clip);
        ID3D11ShaderResourceView* const view = *(ID3D11ShaderResourceView* const*)step.texture; // that's what a t_texture is here, see platform::make_texture()
        if (view != bound || !view)
            context->PSSetShaderResources(0, 1, &view);
        if (ours && view && view != bound && is_mask(view) != mask) {
            mask = !mask;
            context->PSSetShader(mask ? drawing_mask : drawing, nullptr, 0);
        }
        bound = view;
        context->DrawIndexed(step.count, step.first, (INT)step.vertex);
    }
    if (!effects_only) // the next frame begins with clearing
        begin();
    return true;
}
