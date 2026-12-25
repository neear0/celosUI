#include "../ui.h"
#include "shaping.h"

using namespace celosia::resources;
using namespace celosia::resources::shaping;

float t_layout::place(const t_line& line, int i) const {
    float end = line.back ? 0.f : line.width;
    for (int n = line.parts; n < line.parts_end; n++) {
        const t_part& part = parts[n];
        if (i >= part.begin && i < part.end) {
            const float along = (part.right - part.left) * (i - part.begin) / (part.end - part.begin);
            return part.back ? part.right - along : part.left + along;
        }
        if (i == part.end && i == line.end)
            end = part.back ? part.left : part.right;
    }
    return i <= line.begin && line.end > line.begin ? (line.back ? line.width : 0.f) : end;
}

float t_layout::at(const t_line& line, float x) const {
    if (x < 0.f || x >= line.width || line.parts == line.parts_end)
        return (float)((x < 0.f) == line.back ? line.end : line.begin);
    int n = line.parts;
    while (n + 1 < line.parts_end && x >= parts[n].right)
        n++;
    const t_part& part = parts[n];
    const float along = part.right > part.left ? ImSaturate((x - part.left) / (part.right - part.left)) : 0.f;
    return part.begin + (part.back ? 1.f - along : along) * (part.end - part.begin);
}

static int direction_of(unsigned int c); // 1 for a letter that goes to the right, -1 to the left, 0 for all that isn't one

bool shaping::goes_left(std::string_view paragraph, bool without_letters) {
    for (const char* at = paragraph.data(), *end = at + paragraph.size(); at < end; ) {
        unsigned int c = (unsigned char)*at;
        if (c < 0x80) {
            at++;
            if ((c | 32) - 'a' < 26)
                return false;
            continue;
        }
        at += ImTextCharFromUtf8(&c, at, end);
        if (const int direction = direction_of(c))
            return direction < 0;
    }
    return without_letters;
}

#ifndef CELOSUI_SCRIPTS

static int direction_of(unsigned int c) { // about, text from right to left isn't drawn right without it either
    const auto in = [c](unsigned int first, unsigned int last) { return c >= first && c <= last; };
    if ((in(0x80, 0xBF) && c != 0xAA && c != 0xB5 && c != 0xBA) || c == 0xD7 || c == 0xF7 || in(0x2000, 0x2BFF) || in(0x2E00, 0x2E7F) || in(0x3000, 0x3020) || in(0xFE00, 0xFE0F) || c >= 0x1F000)
        return 0;
    return in(0x590, 0x8FF) || in(0xFB1D, 0xFDFF) || in(0xFE70, 0xFEFC) ? -1 : 1;
}

bool shaping::needed(const char*, const char*) { return false; }
const t_layout& shaping::layout(ImFont*, std::string_view, float, e_direction) {
    static const t_layout none;
    return none;
}
void shaping::draw(ImDrawList*, ImFont*, float, ImVec2, ImU32, const ImVec4&, const t_layout&, bool) {}
void shaping::install(ImFontAtlas*) {}
void shaping::new_frame() {}
void shaping::clear() {}

#else

#include <hb.h>
#include <SheenBidi/SheenBidi.h>

namespace {
    struct t_cluster { // a part before it has a place
        int begin, end;
        int glyphs, glyphs_end; // in glyphs, x is from its left
        float advance;
        SBLevel level;          // odd ones go from right to left
        bool blank;
    };
    struct t_kept {
        std::string text;
        ImFont* font;
        float size, wrap_width;
        SBLevel direction;
        int used;
        t_layout layout;
    };
    struct t_shaper { // a font file, for harfbuzz
        hb_font_t* font = nullptr;
        float em = 0.f;
    };

    // shaping takes a few microseconds a word, so what's shown is kept
    std::unordered_map<size_t, std::unique_ptr<t_kept>> layouts;
    constexpr size_t kept_at_least = 512;
    size_t clean_at = kept_at_least;
    int now = 0;

    std::vector<t_shaper> shapers; // the same numbers as fonts.cpp's
    hb_buffer_t* buffer = nullptr;
    std::vector<SBLevel> levels;     // of every byte of the paragraph
    std::vector<t_cluster> clusters; // in the order they're read
    std::vector<t_glyph> glyphs;
    std::vector<int> order;

    bool in(unsigned int c, unsigned int first, unsigned int last) { return c >= first && c <= last; }

    bool shaped(unsigned int c) { // it's drawn in another way than on its own
        return in(c, 0x590, 0x109F) || in(c, 0x1780, 0x17FF) || in(c, 0x1CD0, 0x1CFF) || in(c, 0xA8E0, 0xA8FF) || in(c, 0xFB1D, 0xFDFF) || in(c, 0xFE70, 0xFEFC);
    }
    bool sticks(unsigned int c) { return in(c, 0x300, 0x36F) || c == 0x200C || c == 0x200D || c == 0x25CC; } // goes with a shaped one before it
    bool is_blank(unsigned int c) { return c == ' ' || c == '\t' || c == 0x3000; }

    float whole(float x) { return floorf(x + 0.5f); }
}

static int direction_of(unsigned int c) {
    const SBBidiType type = SBCodepointGetBidiType(c);
    return type == SBBidiTypeL ? 1 : type == SBBidiTypeR || type == SBBidiTypeAL ? -1 : 0;
}

bool shaping::needed(const char* text, const char* end) {
    for (const char* at = text; at < end; ) {
        const unsigned char first = (unsigned char)*at;
        if (first < 0xD6) { // most text has nothing but these
            at++;
            continue;
        }
        unsigned int c;
        if (first <= 0xE1 || first == 0xEA || first == 0xEF) {
            at += ImTextCharFromUtf8(&c, at, end);
            if (shaped(c))
                return true;
        }
        else if (first == 0xE2 && end - at >= 3 && (unsigned char)at[1] == 0x80 && ((unsigned char)at[2] == 0x8F || in((unsigned char)at[2], 0xAA, 0xAE))) // it says which way it goes
            return true;
        else
            at++;
    }
    return false;
}

static hb_font_t* shaper(const t_source& from) {
    if ((size_t)from.face >= shapers.size())
        shapers.resize(from.face + 1);
    t_shaper& shaper = shapers[from.face];
    if (!shaper.font) {
        hb_blob_t* blob = hb_blob_create((const char*)from.data, (unsigned int)from.data_size, HB_MEMORY_MODE_READONLY, nullptr, nullptr);
        hb_face_t* face = hb_face_create(blob, 0);
        shaper.font = hb_font_create(face);
        hb_face_destroy(face); // the font has them now
        hb_blob_destroy(blob);
    }
    if (shaper.em != from.em) {
        shaper.em = from.em;
        hb_font_set_scale(shaper.font, (int)(from.em * 64.f), (int)(from.em * 64.f));
    }
    return shaper.font;
}

static void shape(std::string_view text, int begin, int end, const t_source& from, SBLevel level) { // one script, one font, one direction
    if (!buffer)
        buffer = hb_buffer_create();
    hb_buffer_clear_contents(buffer);
    hb_buffer_add_utf8(buffer, text.data(), (int)text.size(), begin, end - begin); // it looks at the letters around it too
    hb_buffer_set_direction(buffer, level & 1 ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    hb_buffer_guess_segment_properties(buffer);
    hb_shape(shaper(from), buffer, nullptr, 0);
    unsigned int count = 0;
    const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer, &count);
    const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer, &count);

    // the glyphs are from left to right. the clusters go into the order they're read, their glyphs stay
    const size_t first = clusters.size();
    for (unsigned int i = 0; i < count; ) {
        t_cluster cluster = { (int)infos[i].cluster, end, (int)glyphs.size(), 0, 0.f, level, false };
        for (; i < count && (int)infos[i].cluster == cluster.begin; i++) {
            glyphs.push_back({ glyph(from.face, infos[i].codepoint), cluster.advance + positions[i].x_offset / 64.f, -whole(positions[i].y_offset / 64.f) });
            if (positions[i].x_advance != 0)
                cluster.advance += positions[i].x_advance / 64.f + (from.bold ? from.em / 24.f : 0.f); // what FT_GlyphSlot_Embolden() adds
        }
        cluster.glyphs_end = (int)glyphs.size();
        clusters.push_back(cluster);
    }
    if (level & 1)
        std::reverse(clusters.begin() + first, clusters.end());
    float width = 0.f;
    for (size_t i = first; i < clusters.size(); i++) {
        if (i + 1 < clusters.size())
            clusters[i].end = clusters[i + 1].begin;
        width += clusters[i].advance;
    }
    if (clusters.size() > first) // what's after it starts on a whole pixel
        clusters.back().advance += ceilf(width - 0.01f) - width;
}

static void add_plain(ImFont* font, std::string_view text, int begin, int end, unsigned int c) {
    const SBLevel level = levels[begin];
    if (level & 1) // brackets open to the other side
        if (const unsigned int mirrored = c <= IM_UNICODE_CODEPOINT_MAX ? SBCodepointGetMirror(c) : 0)
            c = mirrored;
    const float advance = c == '\r' ? 0.f : font->FindGlyph(c)->AdvanceX;
    glyphs.push_back({ c, 0.f, 0.f });
    clusters.push_back({ begin, end, (int)glyphs.size() - 1, (int)glyphs.size(), advance, level, is_blank(c) });
}

static void read(ImFont* font, std::string_view text, int begin, int end) { // a paragraph, into clusters
    const char* const start = text.data();
    const auto character = [&](int i, unsigned int* c) { return i + ImTextCharFromUtf8(c, start + i, start + end); };
    for (int i = begin; i < end; ) {
        unsigned int c;
        const int after = character(i, &c);
        if (!shaped(c)) {
            const int next = i + fonts::next(start + i, start + end, &c); // an emoji may be several
            add_plain(font, text, i, next, c);
            i = next;
            continue;
        }
        // on as long as it's the same script in the same font and direction
        const t_source from = source(font, c);
        SBScript script = SBCodepointGetScript(c);
        const auto any = [](SBScript s) { return s == SBScriptZYYY || s == SBScriptZINH; };
        int to = after;
        while (to < end && levels[to] == levels[i]) {
            unsigned int following;
            const int next = character(to, &following);
            if (!sticks(following)) {
                const SBScript its = SBCodepointGetScript(following);
                if (!shaped(following) || (its != script && !any(its) && !any(script)) || source(font, following).face != from.face)
                    break;
                if (any(script))
                    script = its;
            }
            to = next;
        }
        if (from.face >= 0)
            shape(text, i, to, from, levels[i]);
        else if (const unsigned int number = word(font, text.substr(i, to - i))) {
            glyphs.push_back({ number, 0.f, 0.f });
            clusters.push_back({ i, to, (int)glyphs.size() - 1, (int)glyphs.size(), font->FindGlyph(number)->AdvanceX, levels[i], false });
        }
        else
            for (int at = i; at < to; ) {
                const int next = character(at, &c);
                add_plain(font, text, at, next, c);
                at = next;
            }
        i = to;
    }
}

static void find_levels(std::string_view text, SBLevel direction, bool* back) { // 0, 1 or one of the defaults
    *back = direction == 1 || direction == SBLevelDefaultRTL;
    levels.assign(text.size(), *back ? 1 : 0);
    const SBCodepointSequence sequence = { SBStringEncodingUTF8, text.data(), text.size() };
    SBAlgorithmRef algorithm = text.empty() ? nullptr : SBAlgorithmCreate(&sequence);
    for (size_t at = 0; algorithm && at < text.size(); ) { // it also ends a paragraph at a few other characters than \n
        SBParagraphRef paragraph = SBAlgorithmCreateParagraph(algorithm, at, text.size() - at, direction);
        if (!paragraph)
            break;
        if (at == 0)
            *back = SBParagraphGetBaseLevel(paragraph) & 1;
        const size_t length = SBParagraphGetLength(paragraph);
        std::copy_n(SBParagraphGetLevelsPtr(paragraph), length, levels.begin() + at);
        SBParagraphRelease(paragraph);
        if (length == 0)
            break;
        at += length;
    }
    if (algorithm)
        SBAlgorithmRelease(algorithm);
}

static void add_line(t_layout& layout, int begin, int end, bool back, int first, int last) { // the clusters from first up to last
    t_line line = { begin, end, (int)layout.glyphs.size(), 0, (int)layout.parts.size(), 0, 0.f, 0.f, back };
    order.clear();
    for (int i = first; i < last; i++)
        order.push_back(i);
    for (int i = last - 1; i >= first && clusters[i].blank; i--) // spaces at the end go with the paragraph
        clusters[i].level = back;
    int highest = 0;
    for (int i = first; i < last; i++)
        highest = ImMax(highest, (int)clusters[i].level);
    for (int level = highest; level > 0; level--) // each level turns around what's in it
        for (int i = 0; i < (int)order.size(); i++) {
            int to = i;
            while (to < (int)order.size() && clusters[order[to]].level >= level)
                to++;
            if (to > i) {
                std::reverse(order.begin() + i, order.begin() + to);
                i = to;
            }
        }
    float x = 0.f;
    for (const int i : order) {
        const t_cluster& cluster = clusters[i];
        for (int n = cluster.glyphs; n < cluster.glyphs_end; n++)
            if (glyphs[n].c > 32)
                layout.glyphs.push_back({ glyphs[n].c, whole(x + glyphs[n].x), glyphs[n].y });
        layout.parts.push_back({ cluster.begin, cluster.end, x, x + cluster.advance, (cluster.level & 1) != 0 });
        x += cluster.advance;
    }
    line.width = whole(x);
    line.glyphs_end = (int)layout.glyphs.size();
    line.parts_end = (int)layout.parts.size();
    layout.lines.push_back(line);
}

static void lay_out(t_layout& layout, ImFont* font, std::string_view text, float wrap_width, SBLevel direction) {
    for (size_t start = 0; ; ) {
        const size_t newline = text.find('\n', start);
        const std::string_view paragraph = text.substr(start, newline == std::string_view::npos ? newline : newline - start);
        bool back;
        clusters.clear();
        glyphs.clear();
        find_levels(paragraph, direction, &back);
        read(font, paragraph, 0, (int)paragraph.size());

        // broken after spaces, a word that's wider than a line anywhere
        const size_t first_line = layout.lines.size(), first_part = layout.parts.size();
        const int count = (int)clusters.size();
        int line = 0, word_end = -1, next_word = 0; // where the line can break: this one ends at word_end, the next starts at next_word
        float x = 0.f, x_next = 0.f;
        const auto end_line = [&](int to) { add_line(layout, line < count ? clusters[line].begin : (int)paragraph.size(), to > line ? clusters[to - 1].end : line < count ? clusters[line].begin : (int)paragraph.size(), back, line, to); };
        for (int i = 0; wrap_width > 0.f && i < count; i++) {
            const t_cluster& cluster = clusters[i];
            if (cluster.blank) {
                if (i == 0 || !clusters[i - 1].blank)
                    word_end = i;
                x += cluster.advance;
                next_word = i + 1;
                x_next = x;
                continue;
            }
            if (x + cluster.advance > wrap_width && i > line) {
                if (word_end > line) {
                    end_line(word_end);
                    line = next_word;
                    x -= x_next;
                }
                if (x + cluster.advance > wrap_width && i > line) {
                    end_line(i);
                    line = i;
                    x = 0.f;
                }
                word_end = -1;
            }
            x += cluster.advance;
        }
        end_line(count);
        for (size_t i = first_line; i < layout.lines.size(); i++) {
            layout.lines[i].begin += (int)start;
            layout.lines[i].end += (int)start;
        }
        for (size_t i = first_part; i < layout.parts.size(); i++) {
            layout.parts[i].begin += (int)start;
            layout.parts[i].end += (int)start;
        }
        if (newline == std::string_view::npos)
            break;
        start = newline + 1;
    }
    if (layout.lines.size() > 1 && layout.lines.back().begin == layout.lines.back().end)
        layout.lines.pop_back(); // like for all other text, one after the last newline isn't counted
    for (const t_line& line : layout.lines)
        layout.width = ImMax(layout.width, line.width);
    for (t_line& line : layout.lines)
        if (line.back)
            line.x = layout.width - line.width;
}

const t_layout& shaping::layout(ImFont* font, std::string_view text, float wrap_width, e_direction goes) {
    const SBLevel direction = goes == automatic ? (core::mirrored() ? SBLevelDefaultRTL : SBLevelDefaultLTR) : goes == to_left ? 1 : 0;
    size_t key = std::hash<std::string_view>()(text);
    const auto mix = [&key](size_t with) { key = (key ^ with) * (size_t)0x9E3779B97F4A7C15ull; };
    mix((size_t)font);
    mix(std::hash<float>()(font->FontSize));
    mix(std::hash<float>()(wrap_width));
    mix(direction);
    const auto found = layouts.find(key);
    if (found != layouts.end()) {
        t_kept& kept = *found->second;
        if (kept.text == text && kept.font == font && kept.size == font->FontSize && kept.wrap_width == wrap_width && kept.direction == direction) {
            kept.used = now;
            return kept.layout;
        }
    }
    if (layouts.size() >= clean_at) { // the ones that weren't shown for a while
        std::erase_if(layouts, [](const auto& entry) { return now - entry.second->used > 8; });
        clean_at = ImMax(kept_at_least, layouts.size() * 2);
    }
    std::unique_ptr<t_kept>& kept = layouts[key];
    kept = std::make_unique<t_kept>(t_kept{ std::string(text), font, font->FontSize, wrap_width, direction, now, {} });
    lay_out(kept->layout, font, kept->text, wrap_width, direction);
    return kept->layout;
}

void shaping::draw(ImDrawList* drawlist, ImFont* font, float scale, ImVec2 pos, ImU32 color, const ImVec4& clip, const t_layout& layout, bool cut) {
    const float height = font->FontSize * scale;
    float y = IM_TRUNC(pos.y);
    const float left = IM_TRUNC(pos.x);
    for (const t_line& line : layout.lines) {
        if (y > clip.w)
            break;
        if (y + height >= clip.y)
            for (int n = line.glyphs; n < line.glyphs_end; n++) {
                const t_glyph& at = layout.glyphs[n];
                const ImFontGlyph* glyph = font->FindGlyph(at.c);
                const float x = left + (line.x + at.x) * scale;
                ImVec2 from(x + glyph->X0 * scale, y + (glyph->Y0 + at.y) * scale), to(x + glyph->X1 * scale, y + (glyph->Y1 + at.y) * scale);
                if (!glyph->Visible || to.x < clip.x || from.x > clip.z)
                    continue;
                ImVec2 uv_min(glyph->U0, glyph->V0), uv_max(glyph->U1, glyph->V1);
                if (cut) {
                    const ImVec2 per_pixel((uv_max.x - uv_min.x) / (to.x - from.x), (uv_max.y - uv_min.y) / (to.y - from.y));
                    const ImVec2 inner_min(ImMax(from.x, clip.x), ImMax(from.y, clip.y)), inner_max(ImMin(to.x, clip.z), ImMin(to.y, clip.w));
                    if (inner_min.x >= inner_max.x || inner_min.y >= inner_max.y)
                        continue;
                    uv_max = ImVec2(uv_max.x - (to.x - inner_max.x) * per_pixel.x, uv_max.y - (to.y - inner_max.y) * per_pixel.y);
                    uv_min = ImVec2(uv_min.x + (inner_min.x - from.x) * per_pixel.x, uv_min.y + (inner_min.y - from.y) * per_pixel.y);
                    from = inner_min;
                    to = inner_max;
                }
                drawlist->PrimReserve(6, 4);
                drawlist->PrimRectUV(from, to, uv_min, uv_max, glyph->Colored ? color | ~IM_COL32_A_MASK : color);
            }
        y += height;
    }
}

void shaping::install(ImFontAtlas* atlas) {
    atlas->ShapedSize = [](ImFont* font, float wrap_width, const char* text, const char* end, ImVec2* size) {
        if (!needed(text, end))
            return false;
        const t_layout& all = layout(font, { text, (size_t)(end - text) }, wrap_width);
        *size = ImVec2(all.width, all.lines.size() * font->FontSize);
        return true;
    };
    atlas->DrawShaped = [](ImDrawList* drawlist, ImFont* font, float scale, const ImVec2& pos, ImU32 color, const ImVec4& clip, const char* text, const char* end, float wrap_width, bool cut) {
        if (!needed(text, end))
            return false;
        draw(drawlist, font, scale, pos, color, clip, layout(font, { text, (size_t)(end - text) }, wrap_width), cut);
        return true;
    };
}

void shaping::new_frame() { now++; }
void shaping::clear() { layouts.clear(); }

#endif
