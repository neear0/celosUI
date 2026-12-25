#include "../ui.h"
#include "breaks.h"
#include "shaping.h"
#include <algorithm>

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
    const float along = part.right > part.left ? saturate((x - part.left) / (part.right - part.left)) : 0.f;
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
        at += read_character(&c, at, end);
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
static const t_layout none;
const t_layout& shaping::layout(t_typeface*, std::string_view, float, e_direction) { return none; }
const t_layout& shaping::layout(const t_span*, int, std::string_view, float, e_direction) { return none; }
void shaping::draw(t_drawlist*, t_typeface*, float, t_vec2, t_rgba, const t_vec4&, const t_layout&, bool) {}
void shaping::draw_parts(t_drawlist*, t_typeface*, t_vec2, t_rgba, const t_vec4&, const t_layout&, const t_line&, int, int) {}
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
        std::vector<t_span> spans;
        std::vector<float> sizes; // of their fonts
        float wrap_width;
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
    std::vector<unsigned char> starts; // of its lines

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
            at += read_character(&c, at, end);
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

static void add_plain(t_typeface* font, std::string_view text, int begin, int end, unsigned int c) {
    const SBLevel level = levels[begin];
    if (level & 1) // brackets open to the other side
        if (const unsigned int mirrored = c <= last_character ? SBCodepointGetMirror(c) : 0)
            c = mirrored;
    const float advance = c == '\r' ? 0.f : font->FindGlyph(c)->AdvanceX;
    glyphs.push_back({ c, 0.f, 0.f });
    clusters.push_back({ begin, end, (int)glyphs.size() - 1, (int)glyphs.size(), advance, level, is_blank(c) });
}

static void read(t_typeface* font, std::string_view text, int begin, int end) { // a paragraph, into clusters
    const char* const start = text.data();
    const auto character = [&](int i, unsigned int* c) { return i + read_character(c, start + i, start + end); };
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

static void find_levels(std::string_view text, SBLevel direction, bool* back, std::vector<SBLevel>& levels) { // 0, 1 or one of the defaults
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

// what goes from left to right on its own is put between two characters for that (LRI and PDI), which aren't in the text
static void find_levels(std::string_view text, const t_span* spans, int start, SBLevel direction, bool* back) {
    static std::string isolated;
    static std::vector<SBLevel> found;
    constexpr std::string_view begins = "\xE2\x81\xA6", ends = "\xE2\x81\xA9";
    const auto each = [&](const auto& what) { // with where it begins and ends
        const t_span* span = spans;
        for (int at = 0; at < (int)text.size(); span++) {
            const int end = smaller(span->end - start, (int)text.size());
            if (end > at)
                what(at, end, span->apart);
            at = larger(at, end);
        }
    };
    bool any = false;
    each([&](int, int, bool apart) { any |= apart; });
    if (!any)
        return find_levels(text, direction, back, levels);
    isolated.clear();
    each([&](int from, int to, bool apart) {
        isolated += apart ? begins : "";
        isolated += text.substr(from, to - from);
        isolated += apart ? ends : "";
    });
    find_levels(isolated, direction, back, found);
    levels.clear();
    size_t at = 0;
    each([&](int from, int to, bool apart) {
        at += apart ? begins.size() : 0;
        levels.insert(levels.end(), found.begin() + at, found.begin() + at + (to - from));
        at += (to - from) + (apart ? ends.size() : 0);
    });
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
        highest = larger(highest, (int)clusters[i].level);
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
        layout.parts.push_back({ cluster.begin, cluster.end, x, x + cluster.advance, (cluster.level & 1) != 0, (int)layout.glyphs.size() });
        for (int n = cluster.glyphs; n < cluster.glyphs_end; n++)
            if (glyphs[n].c > 32)
                layout.glyphs.push_back({ glyphs[n].c, whole(x + glyphs[n].x), glyphs[n].y });
        x += cluster.advance;
    }
    line.width = whole(x);
    line.glyphs_end = (int)layout.glyphs.size();
    line.parts_end = (int)layout.parts.size();
    layout.lines.push_back(line);
}

static void add_room(size_t first, float room) { // left and right of the clusters from that one on
    if (clusters.size() == first || room <= 0.f)
        return;
    const auto back = [](size_t i) { return (clusters[i].level & 1) != 0; };
    size_t left = first, right = clusters.size() - 1;
    while (back(left) && left + 1 < clusters.size() && back(left + 1)) // the last one of what goes from right to left is on its left
        left++;
    while (back(right) && right > first && back(right - 1))
        right--;
    for (int n = clusters[left].glyphs; n < clusters[left].glyphs_end; n++)
        glyphs[n].x += room;
    clusters[left].advance += room;
    clusters[right].advance += room;
}

static void lay_out(t_layout& layout, const t_span* spans, std::string_view text, float wrap_width, SBLevel direction) {
    for (size_t start = 0; ; ) {
        const size_t newline = text.find('\n', start);
        const std::string_view paragraph = text.substr(start, newline == std::string_view::npos ? newline : newline - start);
        bool back;
        clusters.clear();
        glyphs.clear();
        while (spans->end <= (int)start && !paragraph.empty())
            spans++;
        find_levels(paragraph, spans, (int)start, direction, &back);
        for (int at = 0; at < (int)paragraph.size(); ) {
            while (spans->end <= (int)start + at)
                spans++;
            const int to = smaller(spans->end - (int)start, (int)paragraph.size());
            const size_t first = clusters.size();
            read(spans->font, paragraph, at, to);
            add_room(first, spans->room);
            at = to;
        }

        // a word that's wider than a line is broken anywhere
        const size_t first_line = layout.lines.size(), first_part = layout.parts.size();
        const int count = (int)clusters.size();
        int line = 0, next = 0; // where the line can break: the next one starts at next
        float x = 0.f, x_next = 0.f;
        const auto end_line = [&](int to) { add_line(layout, line < count ? clusters[line].begin : (int)paragraph.size(), to > line ? clusters[to - 1].end : line < count ? clusters[line].begin : (int)paragraph.size(), back, line, to); };
        if (wrap_width > 0.f)
            breaks::find(paragraph, starts);
        for (int i = 0; wrap_width > 0.f && i < count; i++) {
            const t_cluster& cluster = clusters[i];
            if (i > line && starts[cluster.begin]) {
                next = i;
                x_next = x;
            }
            for (; !cluster.blank && x + cluster.advance > wrap_width && i > line; x -= x_next, x_next = 0.f) { // spaces hang over the end
                if (next == line) {
                    next = i;
                    x_next = x;
                }
                int end = next;
                while (end > line && clusters[end - 1].blank)
                    end--;
                end_line(end);
                line = next;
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
        layout.width = larger(layout.width, line.width);
    for (t_line& line : layout.lines)
        if (line.back)
            line.x = layout.width - line.width;
}

const t_layout& shaping::layout(t_typeface* font, std::string_view text, float wrap_width, e_direction direction) {
    const t_span all = { (int)text.size(), font, 0.f, false };
    return layout(&all, 1, text, wrap_width, direction);
}

const t_layout& shaping::layout(const t_span* spans, int count, std::string_view text, float wrap_width, e_direction goes) {
    const SBLevel direction = goes == automatic ? (core::mirrored() ? SBLevelDefaultRTL : SBLevelDefaultLTR) : goes == to_left ? 1 : 0;
    size_t key = std::hash<std::string_view>()(text);
    const auto mix = [&key](size_t with) { key = (key ^ with) * (size_t)0x9E3779B97F4A7C15ull; };
    for (const t_span* span = spans; span < spans + count; span++) {
        mix((size_t)span->font);
        mix(std::hash<float>()(span->font->FontSize));
        mix(span->end);
    }
    mix(std::hash<float>()(wrap_width));
    mix(direction);
    const auto found = layouts.find(key);
    if (found != layouts.end()) {
        t_kept& kept = *found->second;
        bool same = kept.text == text && kept.wrap_width == wrap_width && kept.direction == direction && (int)kept.spans.size() == count;
        for (int i = 0; same && i < count; i++)
            same = kept.spans[i].end == spans[i].end && kept.spans[i].font == spans[i].font && kept.spans[i].room == spans[i].room && kept.spans[i].apart == spans[i].apart && kept.sizes[i] == spans[i].font->FontSize;
        if (same) {
            kept.used = now;
            return kept.layout;
        }
    }
    if (layouts.size() >= clean_at) { // the ones that weren't shown for a while
        std::erase_if(layouts, [](const auto& entry) { return now - entry.second->used > 8; });
        clean_at = larger(kept_at_least, layouts.size() * 2);
    }
    std::unique_ptr<t_kept>& kept = layouts[key];
    kept = std::make_unique<t_kept>(t_kept{ std::string(text), { spans, spans + count }, {}, wrap_width, direction, now, {} });
    for (const t_span& span : kept->spans)
        kept->sizes.push_back(span.font->FontSize);
    lay_out(kept->layout, spans, kept->text, wrap_width, direction);
    return kept->layout;
}

static void draw_glyphs(t_drawlist* drawlist, t_typeface* font, float scale, t_vec2 pos, t_rgba color, const t_vec4& clip, const t_glyph* first, const t_glyph* last, bool cut) { // pos: of their line
    for (const t_glyph* at = first; at < last; at++) {
        const ImFontGlyph* glyph = font->FindGlyph(at->c);
        const float x = pos.x + at->x * scale, y = pos.y;
        t_vec2 from(x + glyph->X0 * scale, y + (glyph->Y0 + at->y) * scale), to(x + glyph->X1 * scale, y + (glyph->Y1 + at->y) * scale);
        if (!glyph->Visible || to.x < clip.x || from.x > clip.z)
            continue;
        t_vec2 uv_min(glyph->U0, glyph->V0), uv_max(glyph->U1, glyph->V1);
        if (cut) {
            const t_vec2 per_pixel((uv_max.x - uv_min.x) / (to.x - from.x), (uv_max.y - uv_min.y) / (to.y - from.y));
            const t_vec2 inner_min(larger(from.x, clip.x), larger(from.y, clip.y)), inner_max(smaller(to.x, clip.z), smaller(to.y, clip.w));
            if (inner_min.x >= inner_max.x || inner_min.y >= inner_max.y)
                continue;
            uv_max = t_vec2(uv_max.x - (to.x - inner_max.x) * per_pixel.x, uv_max.y - (to.y - inner_max.y) * per_pixel.y);
            uv_min = t_vec2(uv_min.x + (inner_min.x - from.x) * per_pixel.x, uv_min.y + (inner_min.y - from.y) * per_pixel.y);
            from = inner_min;
            to = inner_max;
        }
        drawlist->PrimReserve(6, 4);
        drawlist->PrimRectUV(from, to, uv_min, uv_max, glyph->Colored ? color | ~0xFF000000u : color);
    }
}

void shaping::draw_parts(t_drawlist* drawlist, t_typeface* font, t_vec2 pos, t_rgba color, const t_vec4& clip, const t_layout& layout, const t_line& line, int from, int to) {
    const int last = to < line.parts_end ? layout.parts[to].glyphs : line.glyphs_end;
    draw_glyphs(drawlist, font, 1.f, whole(pos), color, clip, layout.glyphs.data() + layout.parts[from].glyphs, layout.glyphs.data() + last, false);
}

void shaping::draw(t_drawlist* drawlist, t_typeface* font, float scale, t_vec2 pos, t_rgba color, const t_vec4& clip, const t_layout& layout, bool cut) {
    const float height = font->FontSize * scale;
    float y = whole(pos.y);
    const float left = whole(pos.x);
    for (const t_line& line : layout.lines) {
        if (y > clip.w)
            break;
        if (y + height >= clip.y)
            draw_glyphs(drawlist, font, scale, t_vec2(left + line.x * scale, y), color, clip, layout.glyphs.data() + line.glyphs, layout.glyphs.data() + line.glyphs_end, cut);
        y += height;
    }
}

void shaping::install(ImFontAtlas* atlas) {
    atlas->ShapedSize = [](t_typeface* font, float wrap_width, const char* text, const char* end, t_vec2* size) {
        if (!needed(text, end))
            return false;
        const t_layout& all = layout(font, { text, (size_t)(end - text) }, wrap_width);
        *size = t_vec2(all.width, all.lines.size() * font->FontSize);
        return true;
    };
    atlas->DrawShaped = [](t_drawlist* drawlist, t_typeface* font, float scale, const t_vec2& pos, t_rgba color, const t_vec4& clip, const char* text, const char* end, float wrap_width, bool cut) {
        if (!needed(text, end))
            return false;
        draw(drawlist, font, scale, pos, color, clip, layout(font, { text, (size_t)(end - text) }, wrap_width), cut);
        return true;
    };
}

void shaping::new_frame() { now++; }
void shaping::clear() { layouts.clear(); }

#endif
