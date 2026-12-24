#include "../ui.h"
#include "system_fonts.h"

#ifndef _WIN32

bool celosia::resources::system_fonts::available() { return false; }
bool celosia::resources::system_fonts::draw(const t_wanted&, t_drawn*) { return false; }

#else

#include <Windows.h>
#include <dwrite_3.h>
#include <wrl/client.h>
#pragma comment(lib, "dwrite.lib") // for cUI.vcxproj

using Microsoft::WRL::ComPtr;
using celosia::resources::system_fonts::t_drawn;

namespace {
    struct t_layer { // one color of a character, over the ones before it
        std::vector<unsigned char> alpha;
        RECT where;
        float color[4];
    };

    IDWriteFactory4* factory() { // windows 10 and later. it stays until the app ends
        static IDWriteFactory4* made = [] {
            IDWriteFactory4* out = nullptr;
            if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory4), (IUnknown**)&out)))
                out = nullptr;
            return out;
        }();
        return made;
    }

    // gets what a layout is made of: characters that windows found a font for and put together. lives on the stack, so it isn't counted
    struct t_reader final : IDWriteTextRenderer {
        std::vector<t_layer> layers;
        bool color = false, colored = false, missing = false;

        void add(const DWRITE_GLYPH_RUN& run, float x, float y, const float (&tint)[4]) {
            ComPtr<IDWriteGlyphRunAnalysis> analysis;
            if (FAILED(factory()->CreateGlyphRunAnalysis(&run, nullptr, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, x, y, &analysis)))
                return;
            t_layer layer;
            if (FAILED(analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &layer.where)) || layer.where.right <= layer.where.left || layer.where.bottom <= layer.where.top)
                return;
            layer.alpha.resize((size_t)(layer.where.right - layer.where.left) * (layer.where.bottom - layer.where.top));
            if (FAILED(analysis->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &layer.where, layer.alpha.data(), (UINT32)layer.alpha.size())))
                return;
            memcpy(layer.color, tint, sizeof(tint));
            layers.push_back(std::move(layer));
        }

        HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT x, FLOAT y, DWRITE_MEASURING_MODE, const DWRITE_GLYPH_RUN* run, const DWRITE_GLYPH_RUN_DESCRIPTION* about, IUnknown*) override {
            for (UINT32 i = 0; i < run->glyphCount; i++)
                missing |= run->glyphIndices[i] == 0;
            const float white[4] = { 1.f, 1.f, 1.f, 1.f };
            ComPtr<IDWriteColorGlyphRunEnumerator1> parts;
            if (!color || FAILED(factory()->TranslateColorGlyphRun(D2D1_POINT_2F{ x, y }, run, about, (DWRITE_GLYPH_IMAGE_FORMATS)(DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_CFF | DWRITE_GLYPH_IMAGE_FORMATS_COLR), DWRITE_MEASURING_MODE_NATURAL, nullptr, 0, &parts))) {
                add(*run, x, y, white);
                return S_OK;
            }
            BOOL more = FALSE;
            while (SUCCEEDED(parts->MoveNext(&more)) && more) {
                const DWRITE_COLOR_GLYPH_RUN1* part = nullptr;
                if (FAILED(parts->GetCurrentRun(&part)))
                    break;
                const float tint[4] = { part->runColor.r, part->runColor.g, part->runColor.b, part->runColor.a };
                const bool own = part->paletteIndex != 0xFFFF; // otherwise it's in the text's color
                colored |= own;
                add(part->glyphRun, part->baselineOriginX, part->baselineOriginY, own ? tint : white);
            }
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) override { return S_OK; }
        HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) override { return S_OK; }
        HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) override { return S_OK; }
        HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* out) override { *out = FALSE; return S_OK; }
        HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* out) override { *out = { 1.f, 0.f, 0.f, 1.f, 0.f, 0.f }; return S_OK; }
        HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* out) override { *out = 1.f; return S_OK; }
        ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
        ULONG STDMETHODCALLTYPE Release() override { return 1; }
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            if (id == __uuidof(IUnknown) || id == __uuidof(IDWritePixelSnapping) || id == __uuidof(IDWriteTextRenderer)) {
                *out = this;
                return S_OK;
            }
            *out = nullptr;
            return E_NOINTERFACE;
        }
    };
}

bool celosia::resources::system_fonts::available() { return factory() != nullptr; }

bool celosia::resources::system_fonts::draw(const t_wanted& wanted, t_drawn* out) {
    if (!factory() || wanted.text.empty() || wanted.em < 1.f)
        return false;
    wchar_t text[64];
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, wanted.text.data(), (int)wanted.text.size(), text, IM_ARRAYSIZE(text));
    if (length <= 0)
        return false;
    ComPtr<IDWriteTextFormat> format;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(factory()->CreateTextFormat(wanted.color ? L"Segoe UI Emoji" : L"Segoe UI", nullptr, wanted.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
            wanted.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, wanted.em, L"", &format)))
        return false;
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    if (FAILED(factory()->CreateTextLayout(text, (UINT32)length, format.Get(), 10000.f, 10000.f, &layout)))
        return false;
    DWRITE_LINE_METRICS line = {};
    UINT32 lines = 0;
    DWRITE_TEXT_METRICS metrics = {};
    if (FAILED(layout->GetLineMetrics(&line, 1, &lines)) || FAILED(layout->GetMetrics(&metrics)))
        return false;

    t_reader reader;
    reader.color = wanted.color;
    if (FAILED(layout->Draw(nullptr, &reader, -metrics.left, -line.baseline)) || reader.missing) // so its baseline starts at 0
        return false;

    *out = {};
    out->advance = metrics.widthIncludingTrailingWhitespace;
    out->colored = reader.colored;
    if (reader.layers.empty()) // a space
        return true;
    RECT all = reader.layers[0].where;
    for (const t_layer& layer : reader.layers)
        all = { ImMin(all.left, layer.where.left), ImMin(all.top, layer.where.top), ImMax(all.right, layer.where.right), ImMax(all.bottom, layer.where.bottom) };
    out->left = all.left;
    out->top = -all.top;
    out->width = all.right - all.left;
    out->height = all.bottom - all.top;
    std::vector<float> mixed((size_t)out->width * out->height * 4); // multiplied by its alpha
    for (const t_layer& layer : reader.layers) {
        const int across = layer.where.right - layer.where.left;
        for (int y = layer.where.top; y < layer.where.bottom; y++)
            for (int x = layer.where.left; x < layer.where.right; x++) {
                const float alpha = layer.alpha[(size_t)(y - layer.where.top) * across + (x - layer.where.left)] / 255.f * layer.color[3];
                float* to = &mixed[((size_t)(y - all.top) * out->width + (x - all.left)) * 4];
                for (int i = 0; i < 3; i++)
                    to[i] = to[i] * (1.f - alpha) + layer.color[i] * alpha;
                to[3] = to[3] * (1.f - alpha) + alpha;
            }
    }
    out->pixels.resize(mixed.size());
    for (size_t i = 0; i < mixed.size(); i += 4) {
        const float alpha = mixed[i + 3];
        for (int k = 0; k < 3; k++)
            out->pixels[i + k] = alpha > 0.f ? (unsigned char)(ImSaturate(mixed[i + k] / alpha) * 255.f + 0.5f) : 255;
        out->pixels[i + 3] = (unsigned char)(ImSaturate(alpha) * 255.f + 0.5f);
    }
    return true;
}

#endif
