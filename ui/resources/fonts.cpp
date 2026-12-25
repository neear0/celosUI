#include "../ui.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#include FT_TRUETYPE_TABLES_H
#include "breaks.h"
#include "emoji.h"
#include "shaping.h"
#include "system_fonts.h"
#include <algorithm>

// freetype draws a character into the texture the first time an ImFont is asked for it, and present() sends the part that
// changed to the gpu. when the texture is full the next frame starts with a bigger, empty one, and only the characters
// still in use come back into it. fonts only come from memory compiled into the binary, the font parser isn't safe to run
// on files someone else could have placed. what they don't have windows can draw (system_fonts.h)

using namespace celosia::resources::fonts;

namespace {
    struct t_face { // a font file. fonts with the same one share it, whatever their size
        const unsigned char* data;
        int data_size;
        FT_Face face;
        float size = 0.f; // that it's set to, negative for one given as the em size
    };
    struct t_fallback {
        t_face* face;
        float scale;
        e_hinting hinting;
    };
    struct t_size : ImFont { // the characters of a font at a size it isn't used at right now, another ui may have another scale
        float ascent, em;

        t_size(ImFontAtlas* atlas, float size, float ascent, float em) : ImFont(atlas, size), ascent(ascent), em(em) {}
    };
    struct t_added : ImFont { // what add() and get() return
        std::string name;
        t_font font;
        t_face* face;
        float ascent = 0.f; // from the top of a line to where its characters stand
        float em = 0.f;     // the size fallbacks are given to look as big
        std::vector<std::unique_ptr<t_size>> sizes; // the other ones

        t_added(ImFontAtlas* atlas) : ImFont(atlas, 1.f) {}
    };
    struct t_shelf { // a row of characters about as tall as each other
        int y, height, used;
        int sent; // the texture has it up to there
    };

    FT_Library library = nullptr;
    std::vector<std::unique_ptr<t_face>> faces;
    std::vector<t_fallback> fallbacks;
    std::vector<std::unique_ptr<t_added>> list; // never shrinks, the pointers are out there

    ImFontAtlas atlas;
    int width = 1024, height = 512;
    constexpr int largest = 4096; // what every gpu takes
    constexpr int gap = 1;        // between characters, so they don't bleed into each other
    std::vector<ImU32> pixels;
    std::vector<t_shelf> shelves;
    int shelves_end = 0;
    bool send_all = false;        // the texture has nothing of it
    bool full = false;            // something didn't fit

    // emoji in color, see use_emoji(). what's put together from several characters gets a number after all of unicode's
    struct {
        bool on = false;
        t_face* face = nullptr;   // null is windows' own
        float scale = 1.f;
        celosia::resources::emoji::t_joined joined;
    } colors;
    constexpr unsigned int first_joined = IM_UNICODE_CODEPOINT_MAX + 1;
    constexpr size_t most_joined = 4096;
    struct t_together {
        std::string text;
        FT_UInt index;            // in colors.face
    };
    std::vector<t_together> together;
    celosia::t_by_name<unsigned int> together_by_text; // the same as numbers, plus one

    // glyphs that shaping.cpp picked have numbers after those
    constexpr unsigned int first_shaped = first_joined + most_joined;
    struct t_shaped {
        int face;                 // in faces, -1 for a word windows draws
        FT_UInt index;
        std::string word;
    };
    std::vector<t_shaped> shaped;
    std::unordered_map<unsigned long long, unsigned int> shaped_by_index;
    celosia::t_by_name<unsigned int> shaped_by_word; // 0 when windows can't
    constexpr size_t most_words = 4096; // then it starts over
}

static bool place(int w, int h, int* x, int* y) { // finds room in the texture
    w += gap;
    h += gap;
    t_shelf* best = nullptr;
    for (t_shelf& shelf : shelves)
        if (shelf.height >= h && shelf.used + w <= width && (!best || shelf.height < best->height))
            best = &shelf;
    if ((!best || best->height > h + h / 4 + 2) && shelves_end + h <= height && gap + w <= width) { // a row of its own wastes less
        shelves.push_back({ shelves_end, h, gap, gap });
        shelves_end += h;
        best = &shelves.back();
    }
    if (!best)
        return false;
    *x = best->used;
    *y = best->y;
    best->used += w;
    return true;
}

static void clear_texture() { // empties it, but for what the draw lists need to be there: a white pixel and lines of every width
    pixels.assign((size_t)width * height, IM_COL32(255, 255, 255, 0));
    shelves.clear();
    shelves_end = gap;
    full = false;
    for (const auto& font : list) {
        font->ClearGlyphs();
        font->sizes.clear();
    }
    together.clear(); // nothing knows their numbers anymore
    together_by_text.clear();
    shaped.clear();
    shaped_by_index.clear();
    shaped_by_word.clear();
    celosia::resources::shaping::clear();

    const ImVec2 texel(1.f / width, 1.f / height);
    int x = 0, y = 0;
    const int lines_width = IM_DRAWLIST_TEX_LINES_WIDTH_MAX + 2; // the widest one with an empty pixel at both ends
    place(lines_width, IM_DRAWLIST_TEX_LINES_WIDTH_MAX + 1, &x, &y);
    for (int n = 0; n <= IM_DRAWLIST_TEX_LINES_WIDTH_MAX; n++) {
        const int left = x + (lines_width - n) / 2;
        std::fill_n(&pixels[(size_t)(y + n) * width + left], n, IM_COL32_WHITE);
        const float v = (y + n + 0.5f) * texel.y;
        atlas.TexUvLines[n] = ImVec4((left - 1) * texel.x, v, (left + n + 1) * texel.x, v);
    }
    place(2, 2, &x, &y);
    for (int i = 0; i < 4; i++)
        pixels[(size_t)(y + i / 2) * width + x + i % 2] = IM_COL32_WHITE;
    atlas.TexUvWhitePixel = ImVec2((x + 0.5f) * texel.x, (y + 0.5f) * texel.y);

    send_all = true;
    celosia::ui::redraw(); // the same place in it isn't the same picture anymore
}

static void all_sent() {
    send_all = false;
    for (t_shelf& shelf : shelves)
        shelf.sent = shelf.used;
}

static t_face* open(const unsigned char* data, int size) {
    for (const auto& face : faces)
        if (face->data == data)
            return face.get();
    if (!library && FT_Init_FreeType(&library) != 0)
        return nullptr;
    FT_Face face = nullptr;
    if (!data || FT_New_Memory_Face(library, data, size, 0, &face) != 0)
        return nullptr;
    if (!FT_IS_SCALABLE(face) || FT_Select_Charmap(face, FT_ENCODING_UNICODE) != 0) {
        FT_Done_Face(face);
        return nullptr;
    }
    faces.push_back(std::make_unique<t_face>(t_face{ data, size, face }));
    return faces.back().get();
}

static void set_size(t_face* face, float size) { // the height of a line, or the em size when it's negative
    if (face->size == size)
        return;
    face->size = size;
    FT_Size_RequestRec request = {};
    request.type = size < 0.f ? FT_SIZE_REQUEST_TYPE_NOMINAL : FT_SIZE_REQUEST_TYPE_REAL_DIM;
    request.height = (FT_Long)(ImFabs(size) * 64.f);
    FT_Request_Size(face->face, &request);
}

static float size_now(const t_added* font) { return ImMax(1.f, IM_TRUNC(font->font.size * celosia::style::scale)); } // whole pixels, lines are laid out on them

static void measure(t_added* font) { // for its size at the current scale
    font->FontSize = size_now(font);
    font->ClearGlyphs();
    set_size(font->face, font->FontSize);
    const FT_Face face = font->face->face;
    font->ascent = (float)((face->size->metrics.ascender + 63) >> 6);
    font->em = face->size->metrics.y_scale / 65536.f * face->units_per_EM / 64.f;
}

static void change_size(t_added* font) { // the characters it has at this one stay for when it comes back
    const auto trade = [font](t_size& other) {
        std::swap(font->FontSize, other.FontSize);
        std::swap(font->ascent, other.ascent);
        std::swap(font->em, other.em);
        std::swap(font->Advances, other.Advances);
        std::swap(font->Direct, other.Direct);
        font->Pages.swap(other.Pages);
        font->Glyphs.swap(other.Glyphs);
    };
    const float size = size_now(font);
    for (const auto& other : font->sizes)
        if (other->FontSize == size) {
            trade(*other);
            return;
        }
    if (font->Glyphs.Size > 0) {
        font->sizes.push_back(std::make_unique<t_size>(&atlas, size, 0.f, 0.f));
        trade(*font->sizes.back());
    }
    measure(font);
}

static bool takes_no_room(unsigned int c) { // characters that only say how the ones around them are written
    return (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF // joiners and directions
        || (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0xE0000 && c <= 0xE01EF) // variants of the one before
        || (c >= 0x1F3FB && c <= 0x1F3FF); // skin tones
}

// gives a glyph its place in the texture. color(x, y) is what goes there, left and top are from where it starts on the baseline
template <typename F>
static void put(t_added* font, ImFontGlyph* glyph, int w, int h, int left, int top, const F& color) {
    int x, y;
    if (w == 0 || h == 0)
        return;
    if (!place(w, h, &x, &y)) { // it keeps its room, and shows once there's a bigger texture
        full = true;
        celosia::ui::redraw();
        return;
    }
    for (int row = 0; row < h; row++) {
        ImU32* to = &pixels[(size_t)(y + row) * width + x];
        for (int i = 0; i < w; i++)
            to[i] = color(i, row);
    }
    glyph->Visible = true;
    glyph->X0 = (float)left;
    glyph->Y0 = font->ascent - top;
    glyph->X1 = glyph->X0 + w;
    glyph->Y1 = glyph->Y0 + h;
    glyph->U0 = (float)x / width;
    glyph->V0 = (float)y / height;
    glyph->U1 = (float)(x + w) / width;
    glyph->V1 = (float)(y + h) / height;
}

static void put(t_added* font, ImFontGlyph* glyph, FT_GlyphSlot slot) { // what freetype rendered
    const FT_Bitmap& bitmap = slot->bitmap;
    glyph->AdvanceX = (float)((slot->advance.x + 63) >> 6);
    glyph->Colored = bitmap.pixel_mode == FT_PIXEL_MODE_BGRA;
    put(font, glyph, (int)bitmap.width, (int)bitmap.rows, slot->bitmap_left, slot->bitmap_top, [&](int x, int y) -> ImU32 {
        const unsigned char* row = bitmap.buffer + y * bitmap.pitch;
        if (bitmap.pixel_mode == FT_PIXEL_MODE_MONO)
            return IM_COL32(255, 255, 255, (row[x >> 3] >> (7 - (x & 7)) & 1) * 255);
        if (bitmap.pixel_mode != FT_PIXEL_MODE_BGRA)
            return IM_COL32(255, 255, 255, row[x]);
        const unsigned char* from = row + x * 4; // multiplied by its alpha
        const int alpha = from[3];
        if (alpha == 0)
            return IM_COL32(255, 255, 255, 0);
        return IM_COL32(ImMin(from[2] * 255 / alpha, 255), ImMin(from[1] * 255 / alpha, 255), ImMin(from[0] * 255 / alpha, 255), alpha);
    });
}

static bool draw_system(t_added* font, std::string_view text, bool color, ImFontGlyph* glyph) { // windows does
    using namespace celosia::resources;
    system_fonts::t_drawn drawn;
    if (!system_fonts::draw({ .text = text, .em = font->em * (color ? colors.scale : 1.f), .bold = font->font.bold || (font->face->face->style_flags & FT_STYLE_FLAG_BOLD) != 0,
            .italic = font->font.italic || (font->face->face->style_flags & FT_STYLE_FLAG_ITALIC) != 0, .color = color }, &drawn))
        return false;
    glyph->AdvanceX = ceilf(drawn.advance - 0.01f);
    glyph->Colored = drawn.colored;
    put(font, glyph, drawn.width, drawn.height, drawn.left, drawn.top, [&](int x, int y) {
        const unsigned char* at = &drawn.pixels[((size_t)y * drawn.width + x) * 4];
        return IM_COL32(at[0], at[1], at[2], at[3]);
    });
    return true;
}

static bool draw_emoji(t_added* font, unsigned int c, ImFontGlyph* glyph) { // in color, one character or a number of ours
    const t_together* several = c >= first_joined ? &together[c - first_joined] : nullptr;
    char alone[4];
    if (!colors.face)
        return draw_system(font, several ? std::string_view(several->text) : celosia::resources::emoji::utf8(c, alone), true, glyph);
    const FT_Face face = colors.face->face;
    const FT_UInt index = several ? several->index : FT_Get_Char_Index(face, c);
    if (index == 0)
        return false;
    set_size(colors.face, -font->em * colors.scale);
    if (FT_Load_Glyph(face, index, FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING | FT_LOAD_COLOR) != 0 || FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0)
        return false;
    put(font, glyph, face->glyph);
    return true;
}

static FT_UInt index_together(const unsigned int* codes, int count) { // in colors.face. fonts don't agree on whether the variation selectors are part of it
    const FT_Face face = colors.face->face;
    unsigned int glyphs[celosia::resources::emoji::longest];
    for (const bool selectors : { true, false }) {
        int n = 0;
        bool all = true;
        for (int i = 0; i < count; i++)
            if (selectors || codes[i] != 0xFE0F) {
                glyphs[n] = FT_Get_Char_Index(face, codes[i]);
                all &= glyphs[n++] != 0;
            }
        if (!all)
            continue;
        if (n == 1)
            return glyphs[0];
        if (const FT_UInt found = colors.joined.find(glyphs, n))
            return found;
    }
    return 0;
}

static int join(const char* text, const char* end, unsigned int* c) { // ImFontAtlas::JoinChars, while emoji are in color
    using namespace celosia::resources;
    unsigned int codes[emoji::longest];
    int count;
    const int length = (int)(emoji::sequence(text, end, codes, &count) - text);
    if (length == 0)
        return 0;
    const std::string_view all(text, length);
    unsigned int& number = together_by_text[all];
    if (number == 0) {
        const FT_UInt index = colors.face ? index_together(codes, count) : 1;
        if (index == 0 || together.size() >= most_joined) {
            number = UINT_MAX; // each on its own then
            if (together_by_text.size() >= most_joined * 2) // text that's made up, it doesn't get to fill the memory
                together_by_text.clear();
            return 0;
        }
        together.push_back({ std::string(all), index });
        number = (unsigned int)together.size();
    }
    if (number == UINT_MAX)
        return 0;
    *c = first_joined + number - 1;
    return length;
}

static bool draw(t_added* font, t_face* face, const t_fallback* fallback, FT_UInt index, ImFontGlyph* glyph) { // into the texture. fallback null: it's the font's own
    const e_hinting hinting = fallback ? fallback->hinting : font->font.hinting;
    set_size(face, fallback ? -font->em * fallback->scale : font->FontSize);
    const FT_Int32 flags = FT_LOAD_NO_BITMAP | (hinting == hinting_none ? FT_LOAD_NO_HINTING : hinting == hinting_full ? (font->font.pixelated ? FT_LOAD_TARGET_MONO : FT_LOAD_TARGET_NORMAL) : FT_LOAD_TARGET_LIGHT);
    const FT_GlyphSlot slot = face->face->glyph;
    if (FT_Load_Glyph(face->face, index, flags) != 0)
        return false;
    const FT_Long style = !fallback ? 0 : font->face->face->style_flags; // the fallbacks are upright and regular, they follow the font
    if (font->font.bold || (style & FT_STYLE_FLAG_BOLD))
        FT_GlyphSlot_Embolden(slot);
    if (font->font.italic || (style & FT_STYLE_FLAG_ITALIC))
        FT_GlyphSlot_Oblique(slot);
    if (FT_Render_Glyph(slot, font->font.pixelated ? FT_RENDER_MODE_MONO : FT_RENDER_MODE_NORMAL) != 0)
        return false;

    put(font, glyph, slot);
    return true;
}

static bool draw(t_added* font, unsigned int c, ImFontGlyph* glyph) { // with the first font that has it. false when none does
    if (const FT_UInt index = FT_Get_Char_Index(font->face->face, c))
        return draw(font, font->face, nullptr, index, glyph);
    for (const t_fallback& fallback : fallbacks)
        if (const FT_UInt index = FT_Get_Char_Index(fallback.face->face, c))
            return draw(font, fallback.face, &fallback, index, glyph);
    return false;
}

static const t_fallback* fallback_with(const t_added* font, const t_face* face) { // null when it's the font's own
    if (face != font->face)
        for (const t_fallback& fallback : fallbacks)
            if (fallback.face == face)
                return &fallback;
    return nullptr;
}

static bool draw_shaped(t_added* font, const t_shaped& what, ImFontGlyph* glyph) {
    if (what.face < 0)
        return draw_system(font, what.word, false, glyph);
    t_face* face = faces[what.face].get();
    return draw(font, face, fallback_with(font, face), what.index, glyph);
}

celosia::resources::shaping::t_source celosia::resources::shaping::source(ImFont* im, unsigned int c) {
    const t_added* font = static_cast<t_added*>(im);
    const t_face* face = FT_Get_Char_Index(font->face->face, c) ? font->face : nullptr;
    for (size_t i = 0; !face && i < fallbacks.size(); i++)
        if (FT_Get_Char_Index(fallbacks[i].face->face, c))
            face = fallbacks[i].face;
    if (!face)
        return {};
    const t_fallback* fallback = fallback_with(font, face);
    int number = 0;
    while (faces[number].get() != face)
        number++;
    return { number, face->data, face->data_size, font->em * (fallback ? fallback->scale : 1.f), font->font.bold || (fallback && (font->face->face->style_flags & FT_STYLE_FLAG_BOLD)) };
}

unsigned int celosia::resources::shaping::glyph(int face, unsigned int index) {
    unsigned int& number = shaped_by_index[(unsigned long long)face << 32 | index];
    if (number == 0) {
        shaped.push_back({ face, index, {} });
        number = first_shaped + (unsigned int)shaped.size() - 1;
    }
    return number;
}

unsigned int celosia::resources::shaping::word(ImFont* im, std::string_view text) {
    if (!system_fonts::available())
        return 0;
    const auto known = shaped_by_word.find(text);
    if (known != shaped_by_word.end())
        return known->second;
    t_added* font = static_cast<t_added*>(im);
    const unsigned int number = first_shaped + (unsigned int)shaped.size();
    shaped.push_back({ -1, 0, std::string(text) });
    ImFontGlyph glyph = {};
    const bool drawn = draw_system(font, text, false, &glyph);
    if (drawn)
        font->AddGlyph(number, glyph);
    return shaped_by_word[text] = drawn ? number : 0;
}

static void load(ImFont* im, unsigned int c) { // ImFontAtlas::LoadGlyph
    t_added* font = static_cast<t_added*>(im);
    ImFontGlyph glyph = {};
    if (c == '\t')
        glyph.AdvanceX = font->FindGlyph(' ')->AdvanceX * 4.f;
    else if (c >= first_shaped) {
        if (c - first_shaped < shaped.size())
            draw_shaped(font, shaped[c - first_shaped], &glyph);
    }
    else if (colors.on && (c >= first_joined || celosia::resources::emoji::in_color(c)) && draw_emoji(font, c, &glyph))
        ;
    else if (takes_no_room(c) || (c < first_joined && draw(font, c, &glyph)))
        ;
    else if (char text[4]; c > 32 && c < first_joined && draw_system(font, celosia::resources::emoji::utf8(c, text), false, &glyph))
        ;
    else if (c != IM_UNICODE_CODEPOINT_INVALID && c != '?') // the replacement character, a question mark if there's none either
        glyph = *font->FindGlyph(IM_UNICODE_CODEPOINT_INVALID);
    else if (c != '?')
        glyph = *font->FindGlyph('?');
    font->AddGlyph(c, glyph);
}

static ImFont* add_new(const std::string& name, const t_font& font, t_face* face) {
    if (pixels.empty()) {
        atlas.LoadGlyph = load;
        atlas.LastLineBreak = [](const char* line, const char* at, const char* end) { return line + celosia::resources::breaks::last({ line, (size_t)(end - line) }, 0, (int)(at - line)); };
        celosia::resources::shaping::install(&atlas);
        clear_texture();
    }
    list.push_back(std::make_unique<t_added>(&atlas));
    t_added* added = list.back().get();
    added->name = name;
    added->font = font;
    added->face = face;
    measure(added);
    return added;
}

ImFont* celosia::resources::fonts::add(const std::string& name, const t_font& font) {
    t_face* face = open(font.data, font.data_size);
    if (!face) {
        std::cerr << "[fonts] \"" << name << "\" isn't a font that can be used" << std::endl;
        return nullptr;
    }
    ImFont* replaced = nullptr;
    const std::string styled = name + "##";
    for (const auto& added : list)
        if (const bool made = added->name.starts_with(styled); made || added->name == name) { // the first is the one add() made, the ones after it are other sizes of it, bold or slanted
            const t_font before = added->font;
            added->font = font;
            added->font.size = replaced ? before.size : font.size;
            added->font.bold |= made && before.bold;
            added->font.italic |= made && before.italic;
            added->face = face;
            added->sizes.clear();
            measure(added.get());
            if (!replaced)
                replaced = added.get();
        }
    shaping::clear();
    version++;
    return replaced ? replaced : add_new(name, font, face);
}

ImFont* celosia::resources::fonts::get(std::string_view name) {
    for (const auto& font : list)
        if (font->name == name)
            return font.get();
    IM_ASSERT(!list.empty() && "add a font first, initialize::fonts() has the default ones");
    return list[0].get();
}

ImFont* celosia::resources::fonts::get(std::string_view name, float size) {
    const t_added* named = static_cast<t_added*>(get(name));
    for (const auto& font : list)
        if (font->font.size == size && font->name == named->name)
            return font.get();
    t_font font = named->font;
    font.size = size;
    return add_new(named->name, font, named->face);
}

bool celosia::resources::fonts::has(std::string_view name) {
    return std::any_of(list.begin(), list.end(), [name](const auto& font) { return font->name == name; });
}

ImFont* celosia::resources::fonts::styled(const ImFont* of, float size, bool bold, bool italic) {
    const t_added* const from = static_cast<const t_added*>(of);
    const std::string_view name = from->name;
    const char* const as = bold && italic ? "##bold italic" : bold ? "##bold" : italic ? "##italic" : "";
    for (const auto& font : list)
        if (font->font.size == size && std::string_view(font->name).starts_with(name) && std::string_view(font->name).substr(name.size()) == as)
            return font.get();
    t_font font = from->font;
    font.size = size;
    font.bold |= bold;
    font.italic |= italic;
    return add_new(from->name + as, font, from->face);
}

float celosia::resources::fonts::size_of(const ImFont* font) { return static_cast<const t_added*>(font)->font.size; }
float celosia::resources::fonts::line_height(const ImFont* font) { return font->FontSize; }
float celosia::resources::fonts::baseline(const ImFont* font) { return static_cast<const t_added*>(font)->ascent; }

bool celosia::resources::fonts::add_fallback(const unsigned char* data, int data_size, float scale, e_hinting hinting) {
    t_face* face = open(data, data_size);
    if (!face) {
        std::cerr << "[fonts] a fallback isn't a font that can be used" << std::endl;
        return false;
    }
    fallbacks.push_back({ face, scale, hinting });
    for (const auto& font : list) // it may have what they were missing
        font->ClearGlyphs();
    shaping::clear();
    version++;
    return true;
}

bool celosia::resources::fonts::use_emoji(const unsigned char* data, int data_size, float scale) {
    t_face* face = data ? open(data, data_size) : nullptr;
    if (data ? !face || !FT_HAS_COLOR(face->face) : !system_fonts::available())
        return false;
    colors.on = true;
    colors.face = face;
    colors.scale = scale;
    std::vector<unsigned char> table;
    FT_ULong size = 0;
    if (face && FT_Load_Sfnt_Table(face->face, FT_MAKE_TAG('G', 'S', 'U', 'B'), 0, nullptr, &size) == 0) {
        table.resize(size);
        if (FT_Load_Sfnt_Table(face->face, FT_MAKE_TAG('G', 'S', 'U', 'B'), 0, table.data(), &size) != 0)
            table.clear();
    }
    colors.joined.read(std::move(table));
    atlas.JoinChars = join;
    version++;
    if (!pixels.empty())
        clear_texture();
    return true;
}

int celosia::resources::fonts::next(const char* text, const char* end, unsigned int* c) {
    const int length = ImTextCharFromUtf8(c, text, end);
    const int joined = atlas.JoinChars ? join(text, end, c) : 0;
    return joined ? joined : length;
}

void celosia::resources::fonts::new_frame() {
    for (const auto& font : list)
        if (font->FontSize != size_now(font.get()))
            change_size(font.get());

    shaping::new_frame();
    if (shaped_by_word.size() >= most_words)
        clear_texture();

    static bool cleared = false; // last frame
    const bool cleared_before = cleared, grows = full && (width < largest || height < largest);
    cleared = false;
    if (grows)
        (width > height ? height : width) *= 2;
    if (grows || (full && !cleared_before)) { // when a frame shows more than the largest texture holds, the rest stays missing
        clear_texture();
        cleared = true;
    }
    full = false;

    if (atlas.TexID && !grows)
        return;
    const ImTextureID texture = platform::create_texture((const unsigned char*)pixels.data(), width, height, false);
    if (!texture)
        std::cerr << "[fonts] a texture of " << width << "x" << height << " pixels for the text couldn't be made" << std::endl;
    release();
    atlas.TexID = texture;
    all_sent();
}

void celosia::resources::fonts::upload() {
    if (!atlas.TexID)
        return;
    const unsigned char* const rgba = (const unsigned char*)pixels.data();
    if (send_all && platform::update_texture(atlas.TexID, rgba, width, 0, 0, width, height))
        all_sent();
    if (send_all) // it couldn't be, the next frame tries again
        return;
    for (t_shelf& shelf : shelves) // only what's new
        if (shelf.used > shelf.sent && platform::update_texture(atlas.TexID, rgba, width, shelf.sent, shelf.y, shelf.used - shelf.sent, shelf.height, false))
            shelf.sent = shelf.used;
}

void celosia::resources::fonts::restore() { send_all = true; }

void celosia::resources::fonts::release() {
    if (atlas.TexID)
        platform::destroy_texture(atlas.TexID);
    atlas.TexID = nullptr;
}
