#include "../win32/ui_win32.h"
#include "../resources/loading.h"
#include "shaders/clear_dxbc.h"
#include "shaders/cover_dxbc.h"
#include "shaders/halve_dxbc.h"
#include "shaders/soften_dxbc.h"

// d3d11 side of celosia::effects: every effect is a pixel shader that the draw list callback swaps in, everything else stays as
// the renderer set it (except for those reading the backdrop, which don't blend)

static std::vector<celosia::t_loading<ID3D11PixelShader*>> shaders; // by t_shader::index, made while the app starts. some drivers take long for one they don't know yet
static ID3D11Buffer* constant_buffer = nullptr;
static ID3D11Buffer* batch_buffer = nullptr;       // for the effects drawn along with everything else, see effects::batch
static ID3D11VertexShader* cover = nullptr;
static ID3D11PixelShader* halve = nullptr;
static ID3D11PixelShader* soften = nullptr;
static ID3D11PixelShader* nothing = nullptr;

// of the window that's being worked with
static ID3D11Texture2D* backdrop = nullptr;           // copy of the frame the blur reads from
static ID3D11ShaderResourceView* backdrop_view = nullptr;
static bool backdrop_wanted = false; // by an effect, an app without glass doesn't pay for it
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
        release(level.view);
        release(level.target);
    }
    levels.clear();
    celosia::core::changes::lost.clear(); // everything that was in it
    release(backdrop_view);
    release(backdrop);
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

    constant_buffer = renderer::create_constants(celosia::effects::t_fill::max_floats * sizeof(float));
    batch_buffer = renderer::create_constants(celosia::effects::max_batched * sizeof(celosia::effects::t_batched));
    return constant_buffer && batch_buffer;
}

void celosia_win32::effect_renderer::update_backdrop() { // without it the blur draws a plain panel, see backdrop_texture()
    if (!d3d::canvas || !backdrop_wanted)
        return;
    D3D11_TEXTURE2D_DESC desc;
    d3d::canvas->GetDesc(&desc);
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
    release(constant_buffer);
    release(batch_buffer);
    release(cover);
    release(halve);
    release(soften);
    release(nothing);
}

void celosia_win32::effect_renderer::upload_batch() {
    using celosia::effects::batch;
    if (void* const to = batch.empty() ? nullptr : renderer::begin_writing(batch_buffer)) {
        memcpy(to, batch.data(), batch.size() * sizeof(batch[0]));
        d3d::device_context->Unmap(batch_buffer, 0);
    }
    d3d::device_context->PSSetConstantBuffers(1, 1, &batch_buffer); // nothing else uses 1, it stays
}

static D3D11_RECT to_d3d(const t_rect& rect) { return { (LONG)rect.min.x, (LONG)rect.min.y, (LONG)rect.max.x, (LONG)rect.max.y }; }

static void cover_parts(const celosia::core::changes::t_region& parts, t_vec2 size, ID3D11PixelShader* shader) { // of a target that big. cover.hlsl is set
    ID3D11DeviceContext* context = celosia_win32::d3d::device_context;
    celosia_win32::renderer::set_viewport(size);
    context->PSSetShader(shader, nullptr, 0);
    for (int i = 0; i < parts.count; i++) {
        const D3D11_RECT part = to_d3d(parts.rects[i]);
        context->RSSetScissorRects(1, &part);
        context->Draw(3, 0);
    }
}

void celosia_win32::effect_renderer::clear(const celosia::core::changes::t_region& parts) {
    renderer::cover_begins();
    d3d::device_context->VSSetShader(cover, nullptr, 0);
    cover_parts(parts, parts.bounds().max, nothing);
}

static void copy_frame(const celosia::core::drawing::t_copy& copy) { // what's been drawn so far, for the blur to read
    for (int i = 0; i < copy.parts.count; i++) {
        const D3D11_RECT part = to_d3d(copy.parts.rects[i]);
        const D3D11_BOX box = { (UINT)part.left, (UINT)part.top, 0, (UINT)part.right, (UINT)part.bottom, 1 };
        celosia_win32::d3d::device_context->CopySubresourceRegion(backdrop, 0, box.left, box.top, 0, celosia_win32::d3d::canvas, 0, &box);
    }
    celosia::platform::frame_stats.copied_pixels += (int)copy.parts.pixels();
}

static void upload_constants(const celosia::effects::t_command& effect) {
    ID3D11DeviceContext* context = celosia_win32::d3d::device_context;
    if (void* const to = celosia_win32::renderer::begin_writing(constant_buffer)) {
        memcpy(to, &celosia::effects::constants[effect.first], effect.floats * sizeof(float));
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
    celosia_win32::renderer::cover_begins();
    context->VSSetShader(cover, nullptr, 0);
    upload_constants(celosia::effects::commands[copy.soften]);
    for (int i = 0; i < count; i++) {
        const celosia::core::drawing::t_pass& pass = passes[i];
        const t_level& level = levels[pass.level];
        ID3D11ShaderResourceView* none[1 + celosia::effects::max_textures] = {};
        context->PSSetShaderResources(0, (UINT)std::size(none), none); // one may still be the level that's drawn into now
        context->OMSetRenderTargets(1, &level.target, nullptr);
        context->PSSetShaderResources(0, 1, &levels[pass.level - 1].view);
        cover_parts(pass.parts, t_vec2((float)level.width, (float)level.height), pass.soften ? soften : halve);
    }

    celosia_win32::renderer::vertices_begin();
}

static void bind(const celosia::effects::t_command& effect) {
    ID3D11DeviceContext* context = celosia_win32::d3d::device_context;
    if (effect.shader->uses & celosia::effects::uses_backdrop) {
        celosia_win32::renderer::blend(false); // the blur works out the final pixel itself, see blur.hlsl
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

void celosia::platform::draw_effect(const t_drawlist*, const t_draw* command) {
    bind(effects::commands[(size_t)(intptr_t)command->data]);
}

t_texture celosia::platform::backdrop_texture() {
    if (!backdrop_wanted) {
        backdrop_wanted = true;
        celosia_win32::effect_renderer::update_backdrop();
    }
    return backdrop_view ? &backdrop_view : nullptr;
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, backdrop, backdrop_view, backdrop_wanted, levels);
