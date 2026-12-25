#include "document_layout.h"
#include "../resources/breaks.h"
#include "../system/paths.h"
#include <algorithm>
#include <cstddef>

// text goes into lines run by run, each in its font. a line breaks where resources::breaks says, and is as high as the highest
// one in it. what's shaped (arabic, hindi and the like) is put together as a whole, bold and code in it too. the columns of a
// table are as wide as what's in them, and when that's too much as wide as their longest word with a share of what's left

using namespace celosia;
using namespace celosia::markdown;
namespace shaping = celosia::resources::shaping;

static std::string file_in(const std::string& folder, std::string_view address) { // empty for what isn't in there or on another computer
    const std::filesystem::path name = path_of(decoded(address.substr(0, address.find_first_of("?#"))));
    return name.empty() || name.has_root_path() || address.find("://") != address.npos ? "" : utf8_of(path_of(folder) / name);
}

namespace {
    bool has(unsigned char style, e_style what) { return (style & what) != 0; }

    int character(const std::string& text, int i, int end, unsigned int* c) { // how many bytes it is
        *c = (unsigned char)text[i];
        return *c < 0x80 && (unsigned char)text[i + 1] < 0xE0 ? 1 : resources::fonts::next(text.data() + i, text.data() + end, c); // what's after it can belong to it
    }

    float width_of(const t_typeface* font, const std::string& text, int from, int to) { // on one line
        float x = 0.f;
        for (int i = from; i < to; ) {
            unsigned int c;
            i += character(text, i, to, &c);
            x += font->GetCharAdvance(c);
        }
        return x;
    }

    float code_room() { return rounded(style::themes::active.markdown.code_gap * style::scale); }

    struct t_text { // a paragraph, a heading, what's in a table's cell, or a line of code
        int begin, end, runs, runs_end;
        int level = 0;
        unsigned char style = 0; // on top of its runs'
        bool code = false;       // on its own, it has no runs then
    };
    struct t_room { // it goes in
        float x, width;
        e_align align = e_align::none; // none: on the side it begins on
        bool back = false;             // that's on the right for one without any letters
        bool cell = false;             // of a table, which knows how wide it is
    };

    struct t_maker {
        const t_document& document;
        t_layout& out;
        const bool from_right; // the ui is
        const style::t_look::t_markdown& look = style::themes::active.markdown;
        const std::string& text = document.text;
        float widest = 0.f;    // of all that was laid out so far

        static float pixels(float size) { return rounded(size * style::scale); }
        const t_run& run(int i) const { return document.runs[i]; }

        bool goes_left(int runs, int runs_end, bool otherwise) const { // by the first letter that isn't in code
            for (; runs < runs_end; runs++) {
                const std::string_view says = std::string_view(text).substr(run(runs).begin, run(runs).end - run(runs).begin);
                if (const bool left = shaping::goes_left(says, true); !has(run(runs).style, code) && left == shaping::goes_left(says, false))
                    return left;
            }
            return otherwise;
        }

        // a picture is as large as it is, or as wide as there's room. one that isn't there (yet) shows its description
        bool shown(const t_run& of, float width, t_vec2* size) {
            if (of.picture < 0)
                return false;
            const t_picture* found = nullptr;
            for (size_t i = out.boxes.back().pictures; i < out.pictures.size() && !found; i++)
                found = out.pictures[i].link == of.picture ? &out.pictures[i] : nullptr;
            if (!found) {
                const std::string_view address = document.address(of.picture);
                const resources::images::t_image& image = resources::images::get(address);
                t_picture& picture = out.pictures.emplace_back(t_picture{ of.picture, image.texture, image.size });
                if (!image.texture && out.read)
                    picture.file = file_in(out.folder, address);
                if (!picture.file.empty())
                    picture.size = out.read(picture.file, {}).size;
                found = &picture;
            }
            *size = found->size * style::scale;
            if (size->x > width)
                *size = t_vec2(width, size->y * width / size->x);
            *size = whole(*size);
            return found->there();
        }

        void add_stop(int link, const t_rect& rect) { // on with the last one when it's the same link
            const int block = (int)out.boxes.size() - 1;
            const bool same = link >= 0 && (int)out.stops.size() > out.boxes[block].stops && out.stops.back().link == link;
            if (!same)
                out.stops.push_back({ link, block, (int)out.rects.size(), (int)out.rects.size() });
            else if (t_rect& last = out.rects.back(); last.min.y < rect.max.y && last.max.y > rect.min.y && fabsf(last.max.x - rect.min.x) < 0.5f) { // in another font
                last.add(rect);
                return;
            }
            out.rects.push_back(rect);
            out.stops.back().rects_end = (int)out.rects.size();
        }

        float add_line(t_line line, const t_text& what, const t_room& room, bool back, float y) { // its pieces are from its left still. returns where the next one goes
            const t_face& usual = out.face(what.level, what.code ? (unsigned char)code : what.style);
            float under = usual.size - usual.baseline;
            line.baseline = usual.baseline;
            line.pieces_end = (int)out.pieces.size();
            line.level = what.level, line.style = what.style;
            for (int n = line.pieces; n < line.pieces_end; n++) {
                const t_run& of = run(out.pieces[n].run);
                if (t_vec2 size; shown(of, room.width, &size)) {
                    line.baseline = larger(line.baseline, size.y);
                    continue;
                }
                const t_face& face = out.face(what.level, of.style | what.style);
                line.baseline = larger(line.baseline, face.baseline);
                under = larger(under, face.size - face.baseline);
            }
            line.y = y;
            line.height = line.baseline + under;
            const e_align align = room.align != e_align::none ? room.align : back ? e_align::right : e_align::left;
            const float left = align == e_align::left ? 0.f : larger(room.width - line.width, 0.f) * (align == e_align::middle ? 0.5f : 1.f);
            line.x = room.x + whole(left);
            for (int n = line.pieces; n < line.pieces_end; n++) {
                t_piece& piece = out.pieces[n];
                piece.x += line.x;
                const t_run& of = run(piece.run);
                t_vec2 size;
                if (const int link = of.link >= 0 ? of.link : shown(of, room.width, &size) ? -1 : of.picture; link >= 0) // one that isn't there can still be opened
                    add_stop(link, t_rect(piece.x, line.y, piece.x + piece.width, line.y + line.height));
            }
            if (!room.cell)
                widest = larger(widest, align == e_align::right ? out.width - line.x : line.x + line.width);
            out.lines.push_back(line);
            return line.y + line.height + pixels(what.code ? look.code_line_gap : look.line_gap);
        }

        float add_shaped(const t_text& what, const t_room& room, bool back, float y) {
            const int number = (int)out.shaped.size();
            out.shaped.push_back({ what.begin, what.end, what.runs, what.runs_end, what.level, what.style, room.width, back, (int)out.lines.size() });
            const shaping::t_layout& all = out.shape(document, out.shaped[number]);
            for (const shaping::t_line& from : all.lines) {
                t_line line = { from.begin + what.begin, from.end + what.begin, 0.f, from.width, 0.f, 0.f, 0.f, (int)out.pieces.size(), 0 };
                line.shaped = number;
                int in = what.runs;
                for (int n = from.parts; n < from.parts_end && !what.code; n++) {
                    const shaping::t_part& part = all.parts[n];
                    const int begin = part.begin + what.begin, end = part.end + what.begin;
                    while (run(in).end <= begin)
                        in++;
                    while (run(in).begin > begin)
                        in--;
                    if ((int)out.pieces.size() == line.pieces || out.pieces.back().run != in)
                        out.pieces.push_back({ begin, end, part.left, 0.f, in, n });
                    t_piece& piece = out.pieces.back();
                    piece.begin = smaller(piece.begin, begin), piece.end = larger(piece.end, end);
                    piece.width = part.right - piece.x;
                    piece.part_end = n + 1;
                }
                y = add_line(line, what, room, back, y);
            }
            return y;
        }

        float add_text(const t_text& what, const t_room& room, float y) { // returns where what's under it goes
            const std::string_view all = std::string_view(text).substr(what.begin, what.end - what.begin);
            const bool back = goes_left(what.runs, what.runs_end, room.back);
            const float gap = pixels(what.code ? look.code_line_gap : look.line_gap);
            if (shaping::needed(all.data(), all.data() + all.size()))
                return add_shaped(what, room, back, y) - gap;

            const float edge = code_room();
            int start = what.begin, in = what.runs, at = what.begin; // where the line begins, and what goes into it next
            float x = 0.f;
            t_vec2 size;
            open.clear();
            const auto end_line = [&](int end) { // before at, what's between them isn't shown
                t_line line = { start, end, 0.f, 0.f, 0.f, 0.f, 0.f, (int)out.pieces.size(), 0 };
                for (size_t n = 0; n < open.size() && open[n].begin < end; n++) {
                    const t_run& of = run(open[n].run);
                    const float right = n + 1 < open.size() ? open[n + 1].x : x;
                    float width = right - open[n].x;
                    if (!shown(of, room.width, &size)) {
                        const int known = smaller(of.end, at);
                        width -= width_of(out.face(what.level, of.style | what.style).font, text, smaller(end, known), known); // only the last word, or the space after it
                        width += has(of.style, code) && known < of.end ? edge : 0.f;
                    }
                    out.pieces.push_back({ open[n].begin, smaller(of.end, end), open[n].x, width, open[n].run });
                }
                if ((int)out.pieces.size() > line.pieces)
                    line.width = out.pieces.back().x + out.pieces.back().width;
                y = add_line(line, what, room, back, y);
                open.clear();
                x = 0.f;
            };
            const auto spaces_before = [&](int i) {
                while (i > start && (text[i - 1] == ' ' || text[i - 1] == '\t'))
                    i--;
                return i;
            };
            while (in < what.runs_end) {
                const t_run& now = run(in);
                if (at >= now.end) {
                    in++;
                    continue;
                }
                if (shown(now, room.width, &size)) {
                    if (x > 0.f && x + size.x > room.width) {
                        end_line(spaces_before(at));
                        start = at;
                    }
                    open.push_back({ in, at, x });
                    x += size.x;
                    at = now.end;
                    continue;
                }
                const float around = has(now.style, code) ? edge : 0.f, most = room.width - around;
                const t_typeface* const font = out.face(what.level, now.style | what.style).font;
                open.push_back({ in, at, x });
                x += around;
                bool broke = false;
                while (at < now.end && !broke) {
                    if (text[at] == '\n') {
                        end_line(at);
                        start = ++at;
                        broke = true;
                        continue;
                    }
                    unsigned int c;
                    const int length = character(text, at, now.end, &c);
                    const float w = font->GetCharAdvance(c);
                    if (x + w <= most || at == start || c == ' ' || c == '\t') { // spaces hang over the end
                        x += w;
                        at += length;
                        continue;
                    }
                    int next = resources::breaks::last(text, start, at);
                    if (next == start) { // a word longer than a line, it's cut between two letters
                        next = at;
                        if (c >= 0x300) {
                            int letter = start;
                            for (int i = start; i <= at; i = accessibility::word_at(text, i, true).second)
                                letter = i;
                            next = letter > start ? letter : at;
                        }
                    }
                    while (run(in).begin > next)
                        in--;
                    if (const t_run& of = run(in); next > of.begin && shown(of, room.width, &size)) // not in its description
                        next = of.begin > start ? of.begin : of.end;
                    end_line(spaces_before(next));
                    start = at = next;
                    broke = true;
                }
                if (!broke)
                    x += around;
            }
            if (start < what.end || start == what.begin) // a line break at the end doesn't start another one
                end_line(what.end);
            return y - gap;
        }

        float measure(const t_text& what, float most) { // how wide it is when it only breaks where it says so
            const std::string_view all = std::string_view(text).substr(what.begin, what.end - what.begin);
            if (shaping::needed(all.data(), all.data() + all.size()))
                return out.shape(document, { what.begin, what.end, what.runs, what.runs_end, what.level, what.style, 0.f, false, 0 }).width;
            float x = 0.f, widest = 0.f;
            for (int in = what.runs; in < what.runs_end; in++) {
                const t_run& now = run(in);
                if (t_vec2 size; shown(now, most, &size)) {
                    x += size.x;
                    continue;
                }
                x += has(now.style, code) ? code_room() * 2.f : 0.f;
                for (int i = now.begin; i < now.end; ) {
                    const int end = smaller((int)text.find('\n', i), now.end);
                    x += width_of(out.face(what.level, now.style | what.style).font, text, i, end);
                    if (end < now.end) {
                        widest = larger(widest, x);
                        x = 0.f;
                    }
                    i = end + 1;
                }
            }
            return larger(widest, x);
        }

        float longest_word(const t_text& what, float most) { // and when it breaks wherever it can
            resources::breaks::find(std::string_view(text).substr(what.begin, what.end - what.begin), starts);
            float x = 0.f, widest = 0.f;
            for (int in = what.runs; in < what.runs_end; in++) {
                const t_run& now = run(in);
                if (t_vec2 size; shown(now, most, &size)) {
                    widest = larger(widest, size.x);
                    x = 0.f;
                    continue;
                }
                const float around = has(now.style, code) ? code_room() : 0.f;
                x += around;
                for (int i = now.begin; i < now.end; ) {
                    unsigned int c;
                    const int length = character(text, i, now.end, &c);
                    if (starts[i - what.begin] || c == '\n')
                        x = around;
                    if (c != ' ' && c != '\n') {
                        x += out.face(what.level, now.style | what.style).font->GetCharAdvance(c);
                        widest = larger(widest, x + around);
                    }
                    i += length;
                }
                x += around;
            }
            return widest;
        }

        void add_table(const t_block& block, t_box& box) {
            const int columns = block.columns_end - block.columns;
            const float side = smaller(pixels(look.cell_padding), whole(box.width / (columns * 6.f))), above = pixels(look.cell_gap); // a third of it at most
            const auto cell = [&](int row, int column) -> t_text {
                const t_cell& in = document.cells[block.cells + row * columns + column];
                return { .begin = in.begin, .end = in.end, .runs = in.runs, .runs_end = in.runs_end, .style = (unsigned char)(row == 0 ? bold : 0) };
            };
            const float room = larger(box.width - side * 2.f * columns, (float)columns); // for what's in it
            float all = 0.f, words = 0.f;
            widths.assign(columns, 0.f);
            for (int column = 0; column < columns; column++) {
                for (int row = 0; row < block.rows; row++)
                    widths[column] = larger(widths[column], ceilf(measure(cell(row, column), room)));
                all += widths[column];
            }
            if (all > room) {
                least.assign(columns, 0.f);
                for (int column = 0; column < columns; column++) {
                    for (int row = 0; row < block.rows; row++)
                        least[column] = larger(least[column], ceilf(longest_word(cell(row, column), room)));
                    least[column] = smaller(least[column], widths[column]);
                    words += least[column];
                }
                if (words < room)
                    for (int column = 0; column < columns; column++)
                        widths[column] = whole(least[column] + (widths[column] - least[column]) * (room - words) / (all - words));
                else { // some words have to be cut, the longest ones: the others get what they need
                    by_least.resize(columns);
                    for (int column = 0; column < columns; column++)
                        by_least[column] = column;
                    std::sort(by_least.begin(), by_least.end(), [](int a, int b) { return least[a] < least[b] || (least[a] == least[b] && a < b); });
                    float left = room;
                    for (int i = 0; i < columns; i++) {
                        const int column = by_least[i];
                        widths[column] = larger(1.f, whole(smaller(least[column], left / (columns - i))));
                        left -= widths[column];
                    }
                }
            }
            const float right = box.x + box.width;
            box.width = side * 2.f * columns;
            for (const float width : widths)
                box.width += width;
            if (box.back)
                box.x = right - box.width;

            float y = box.y;
            for (int row = 0; row < block.rows; row++) {
                float x = box.back ? box.x + box.width : box.x, bottom = y + above;
                for (int column = 0; column < columns; column++) {
                    const float width = widths[column] + side * 2.f, left = box.back ? x - width : x;
                    const int first = (int)out.lines.size();
                    const e_align align = document.columns[block.columns + column];
                    bottom = larger(bottom, add_text(cell(row, column), { left + side, widths[column], align != e_align::none ? align : box.back ? e_align::right : e_align::left, box.back, true }, y + above));
                    out.columns.push_back({ left, width, first, (int)out.lines.size() });
                    x = box.back ? left : left + width;
                }
                out.rows.push_back({ y, bottom + above - y });
                y = bottom + above;
            }
            box.height = y - box.y;
            widest = larger(widest, box.back ? out.width - box.x : box.x + box.width);
        }

        void add_code(const t_block& block, t_box& box) { // and html, that has nothing around it
            const bool on_sheet = out.sheet.on, filled = block.kind == e_block::code && !on_sheet;
            const t_face face = out.face(0, code);
            const float edge = filled ? pixels(look.block_padding) : 0.f, left = box.x + (on_sheet ? out.code_begins : edge), width = larger(box.x + box.width - (on_sheet ? pixels(4.f) : edge) - left, face.size);
            const int first = (int)out.lines.size();
            float needs = 0.f; // of that
            if (filled) {
                box.header = block.language_end > block.language ? pixels(20.f) : 0.f;
                const float size = pixels(24.f), down = whole(((box.header > 0.f ? edge + box.header : edge * 2.f + face.size) - size) * 0.5f), right = box.x + box.width - smaller(down, edge);
                add_stop(-1, t_rect(right - size, box.y + down, right, box.y + down + size));
                const std::string_view language = document.language(block);
                needs = render::text::size(language.data(), language.data() + language.size(), style::themes::active.fonts.small_text.get()).x + size + edge;
            }
            const t_typeface* const font = face.font;
            float letter = font->GetCharAdvance('0'); // of all of them, in a font that's like that
            for (const char c : { 'i', 'M', ' ', '.' })
                letter = font->GetCharAdvance((unsigned char)c) == letter ? letter : 0.f;
            const int fits = letter > 0.f ? (int)(width / letter) : -1;
            const float gap = pixels(look.code_line_gap), above = on_sheet ? whole(gap * 0.5f) : 0.f; // on a sheet the gap is left over and under each line
            float y = box.y + edge + box.header + above;
            for (int i = block.begin; i <= block.end; ) { // the last one can be empty too
                const int end = smaller((int)text.find('\n', i), block.end);
                unsigned char all = 0, lowest = 0xFF; // of its bytes
                for (int k = i; k < end && end - i <= fits; k++) {
                    all |= (unsigned char)text[k];
                    lowest = smaller(lowest, (unsigned char)text[k]);
                }
                if (end - i <= fits && all < 0x80 && lowest >= ' ') { // nearly all lines are like this
                    out.lines.push_back({ i, end, left, (end - i) * letter, y, face.size, face.baseline, (int)out.pieces.size(), (int)out.pieces.size() });
                    y += face.size + gap;
                }
                else if (shaping::needed(text.data() + i, text.data() + end))
                    y = add_text({ .begin = i, .end = end, .runs = 0, .runs_end = 0, .code = true }, { .x = left, .width = width, .cell = true }, y) + gap;
                else
                    y = add_code_line(i, end, face, left, width, y);
                i = end + 1;
            }
            for (int i = first; i < (int)out.lines.size(); i++)
                needs = larger(needs, out.lines[i].width);
            widest = larger(widest, out.width - box.width + (on_sheet ? left - box.x + pixels(4.f) : edge * 2.f) + needs);
            box.height = y - (on_sheet ? above : gap) + edge - box.y;
        }

        float add_code_line(int begin, int end, const t_face& face, float left, float width, float y) { // with tabs, other letters than ascii's, or one that's too long
            const float tab = face.font->GetCharAdvance(' ') * 4.f;
            int start = begin, from = begin; // of the line, and of a piece in it
            float x = 0.f, from_x = 0.f, indent = -1.f;
            t_line line = { 0, 0, left, 0.f, 0.f, face.size, face.baseline, (int)out.pieces.size(), 0 };
            const auto end_piece = [&](int at) {
                if (at > from)
                    out.pieces.push_back({ from, at, left + from_x, x - from_x, code_run });
            };
            const auto end_line = [&](int at) {
                if ((int)out.pieces.size() > line.pieces || from_x > 0.f) // it's cut at its tabs, or begins further in
                    end_piece(at);
                line.begin = start, line.end = at, line.width = x, line.y = y;
                line.pieces_end = (int)out.pieces.size();
                out.lines.push_back(line);
                line.pieces = line.pieces_end;
                y += face.size + pixels(look.code_line_gap);
            };
            for (int i = begin; i < end; ) {
                unsigned int c;
                const int length = character(text, i, end, &c);
                if (c == '\t') { // up to the next stop, there's one every four letters
                    end_piece(i);
                    from_x = (whole(x / tab + 0.01f) + 1.f) * tab;
                    out.pieces.push_back({ i, i + 1, left + x, from_x - x, tab_run });
                    x = from_x;
                    from = i += length;
                    continue;
                }
                if (indent < 0.f && c != ' ')
                    indent = x < width * 0.5f ? x : 0.f; // where it goes on when it's too long
                const float w = face.font->GetCharAdvance(c);
                if (x + w > width && i > start && c != ' ') {
                    int next = resources::breaks::last(text, start, i);
                    if (next <= start || next < from || width_of(face.font, text, start, next) <= indent)
                        next = i;
                    x -= width_of(face.font, text, next, i);
                    end_line(next);
                    start = from = i = next;
                    x = from_x = indent;
                    continue;
                }
                x += w;
                i += length;
            }
            end_line(end);
            return y;
        }

        void add_fold(const t_block& block, t_box& box) { // as wide as the room there is
            const t_face& face = out.face(0, code);
            box.height = whole(face.size * 1.5f);
            if (out.sheet.opens || block.level > 0)
                add_stop(open_fold, t_rect(box.x, box.y, box.x + box.width, box.y + box.height));
            widest = larger(widest, out.code_begins + render::text::size(fold_text(block), nullptr, face.font).x);
        }

        float gap_before(int b) const {
            if (b == 0 || out.sheet.on)
                return 0.f;
            const t_block& block = document.blocks[b], & before = document.blocks[b - 1];
            if (block.kind == e_block::heading && before.kind != e_block::heading)
                return look.gap_heading;
            const auto says = [](const t_block& of) { return of.kind == e_block::paragraph || of.kind == e_block::heading; };
            for (int p = block.gap || !says(block) || !says(before) ? -1 : block.place; p >= 0; p = document.places[p].parent)
                for (int q = before.place; q >= 0; q = document.places[q].parent)
                    if (!document.places[p].quote && document.places[p].list == document.places[q].list) // in the same list
                        return look.gap_items;
            return look.gap;
        }

        void add(int b) {
            const t_block& block = document.blocks[b];
            t_box box;
            box.lines = (int)out.lines.size(), box.stops = (int)out.stops.size(), box.rows = (int)out.rows.size(), box.columns = (int)out.columns.size();
            box.pieces = (int)out.pieces.size(), box.rects = (int)out.rects.size(), box.shaped = (int)out.shaped.size(), box.pictures = (int)out.pictures.size();
            if (b > 0) {
                const t_box& before = out.boxes[b - 1];
                box.places = larger(before.places, document.blocks[b - 1].place + 1);
                box.y = before.y + before.height + pixels(gap_before(b));
                widest = before.used;
            }
            out.indents.resize(box.places);
            for (int p = box.places; p <= block.place; p++) {
                const t_place& place = document.places[p];
                float indent = place.quote ? look.quote_indent : look.indent;
                if (place.marker == '.' || place.marker == ')')
                    for (int n = place.number / 100; n > 0; n /= 10) // a longer number takes more room
                        indent += look.indent * 0.4f;
                out.indents.push_back((place.parent >= 0 ? out.indents[place.parent] : 0.f) + pixels(indent));
            }
            int root = block.place;
            while (root >= 0 && document.places[root].parent >= 0)
                root = document.places[root].parent;
            box.group = root >= 0 && document.places[root].list >= 0 ? document.places[root].list : root;
            const bool table = block.kind == e_block::table;
            const int cells = block.rows * (block.columns_end - block.columns);
            const bool begins = b == 0 || box.group < 0 || box.group != out.boxes[b - 1].group; // the rest of a list goes on the side its first text does
            box.back = !begins ? out.boxes[b - 1].back : table ? goes_left(document.cells[block.cells].runs, document.cells[block.cells + cells - 1].runs_end, from_right) : goes_left(block.runs, block.runs_end, from_right);
            bool in_item = false;
            for (int p = block.place; p >= 0; p = document.places[p].parent)
                in_item |= !document.places[p].quote;
            const float indent = block.place >= 0 ? smaller(out.indents[block.place], whole(out.width * 0.6f)) : 0.f; // far in there's still room for words
            box.x = box.back ? 0.f : indent;
            box.width = out.width - indent;
            out.boxes.push_back(box); // what's added now goes by it
            switch (block.kind) {
            case e_block::paragraph: case e_block::heading: {
                const t_text all = { block.begin, block.end, block.runs, block.runs_end, block.kind == e_block::heading ? block.level : 0 };
                box.height = add_text(all, { box.x, box.width, !in_item ? e_align::none : box.back ? e_align::right : e_align::left, box.back }, box.y) - box.y; // in a list next to the bullet
                break;
            }
            case e_block::code: case e_block::html: add_code(block, box); break;
            case e_block::table: add_table(block, box); break;
            case e_block::fold: add_fold(block, box); break;
            case e_block::rule: box.height = larger(pixels(1.f), 1.f); break;
            }
            box.lines_end = (int)out.lines.size();
            box.stops_end = (int)out.stops.size();
            box.used = widest;
            out.boxes.back() = box;
        }

        // scratch
        struct t_open { int run, begin; float x; }; // a piece of the line that's being made
        static inline std::vector<t_open> open;
        static inline std::vector<unsigned char> starts;
        static inline std::vector<float> widths, least;
        static inline std::vector<int> by_least;
    };
}

const t_face& t_layout::face(int level, unsigned char style) {
    const e_face which = has(style, code) ? code_face : (e_face)((has(style, bold) ? bold_face : 0) | (has(style, italic) ? italic_face : 0));
    t_face& face = faces[level][which];
    if (face.font)
        return face;
    const style::t_look::t_markdown& look = style::themes::active.markdown;
    const style::themes::t_fonts& fonts = style::themes::active.fonts;
    const float text = resources::fonts::size_of(core::font()), times = level > 0 ? look.headings[level - 1] : 1.f;
    if (level == 0 && which == text_face)
        face = { core::font(), core::font_size() };
    else {
        const bool is_bold = which != code_face && (level > 0 || has(style, bold)), is_italic = has(style, italic);
        const style::themes::t_font& font = which == code_face ? fonts.code : which == bold_italic_face || (level > 0 && which == italic_face) ? fonts.bold_italic : which == italic_face ? fonts.italic : fonts.bold; // headings are bold already
        const float size = font.size > 0.f ? font.size : which == code_face ? text * look.code_size : text;
        const float whole = larger(rounded(size * times), 1.f);
        face.font = which == code_face || resources::fonts::has(font.name) ? resources::fonts::get(font.name, whole) : resources::fonts::styled(core::font(), whole, is_bold, is_italic);
        face.size = resources::fonts::line_height(face.font);
    }
    face.baseline = resources::fonts::baseline(face.font);
    return face;
}

const char* celosia::markdown::fold_text(const t_block& fold) {
    const accessibility::t_words& words = accessibility::words;
    if (fold.rows == 1)
        return fold.level > 0 ? words.more_one : words.unchanged_one;
    static char text[64];
    snprintf(text, sizeof(text), fold.level > 0 ? words.more : words.unchanged, fold.rows);
    return text;
}

bool t_layout::same_as_made(bool from_right) const {
    const style::themes::t_theme& theme = style::themes::active;
    const style::themes::t_font* const fonts[] = { &theme.fonts.bold, &theme.fonts.italic, &theme.fonts.bold_italic, &theme.fonts.code };
    for (int i = 0; i < count(fonts); i++)
        if (made_with.fonts[i].size != fonts[i]->size || made_with.fonts[i].name != fonts[i]->name)
            return false;
    constexpr size_t colors = offsetof(style::t_look::t_markdown, headings); // these don't change where anything is
    return made_with.font == core::font() && made_with.fonts_version == resources::fonts::version && made_with.font_size == core::font_size() && made_with.scale == style::scale && made_with.from_right == from_right
        && memcmp((const char*)&made_with.look + colors, (const char*)&theme.markdown + colors, sizeof(theme.markdown) - colors) == 0;
}

void t_layout::place_columns() {
    const float letter = face(0, code).font->advance('0');
    code_begins = larger(rounded(style::themes::active.markdown.block_padding * style::scale), 1.f);
    if (sheet.digits > 0) {
        numbers_end = code_begins + letter * sheet.digits;
        code_begins = numbers_end + whole(letter * 1.5f);
    }
    if (sheet.signs) {
        signs = code_begins;
        code_begins += letter * 2.f;
    }
}

void t_layout::update(const t_document& document, float room, bool from_right, const t_sheet& on) {
    if (!same_as_made(from_right)) {
        const style::themes::t_fonts& fonts = style::themes::active.fonts;
        made_with = { core::font(), resources::fonts::version, core::font_size(), style::scale, from_right, { fonts.bold, fonts.italic, fonts.bold_italic, fonts.code }, style::themes::active.markdown };
        for (auto& level : faces)
            for (t_face& face : level)
                face = {};
        ready = 0;
    }
    if (width != room || sheet != on) {
        width = room;
        sheet = on;
        ready = 0;
    }
    if (ready == 0 && sheet.on)
        place_columns();
    for (int i = 0, block = 0; i < (int)pictures.size(); i++) { // one came, or is another one now
        while (block + 1 < (int)boxes.size() && boxes[block + 1].pictures <= i)
            block++;
        if (block >= ready)
            break;
        const t_picture& picture = pictures[i];
        const resources::images::t_image& image = resources::images::get(document.address(picture.link));
        if (image.texture != picture.texture || (picture.file.empty() ? image.size : read(picture.file, {}).size) != picture.size)
            changed(block);
    }
    if (ready < (int)boxes.size()) {
        const t_box& from = boxes[ready];
        lines.resize(from.lines), pieces.resize(from.pieces), shaped.resize(from.shaped), rows.resize(from.rows), columns.resize(from.columns);
        stops.resize(from.stops), rects.resize(from.rects), pictures.resize(from.pictures);
        boxes.resize(ready);
    }
    t_maker maker{ document, *this, from_right };
    for (; ready < (int)document.blocks.size(); ready++)
        maker.add(ready);
}

const shaping::t_layout& t_layout::shape(const t_document& document, const t_shaped& what) {
    static std::vector<shaping::t_span> spans;
    spans.clear();
    for (int i = what.runs; i < what.runs_end; i++) {
        const t_run& run = document.runs[i];
        spans.push_back({ run.end - what.begin, face(what.level, run.style | what.style).font, has(run.style, code) ? code_room() : 0.f, has(run.style, code) });
    }
    if (spans.empty())
        spans.push_back({ what.end - what.begin, face(0, code).font, 0.f, true });
    return shaping::layout(spans.data(), (int)spans.size(), std::string_view(document.text).substr(what.begin, what.end - what.begin), what.width, what.back ? shaping::to_left : shaping::to_right);
}

int t_layout::block_at(float y) const {
    return (int)(std::partition_point(boxes.begin(), boxes.end(), [y](const t_box& box) { return box.y + box.height <= y; }) - boxes.begin());
}

std::pair<int, int> t_layout::lines_at(const t_document& document, int block, t_vec2 pos) const {
    const t_box& box = boxes[block];
    const int count = document.blocks[block].columns_end - document.blocks[block].columns;
    if (document.blocks[block].kind != e_block::table)
        return { box.lines, box.lines_end };
    int row = box.rows, column = 0;
    while (row - box.rows + 1 < document.blocks[block].rows && rows[row + 1].y <= pos.y)
        row++;
    const t_column* const in = &columns[box.columns + (row - box.rows) * count];
    for (int i = 1; i < count; i++) // the closest one, they can go from right to left
        if (fabsf(in[i].x + in[i].width * 0.5f - pos.x) - in[i].width * 0.5f < fabsf(in[column].x + in[column].width * 0.5f - pos.x) - in[column].width * 0.5f)
            column = i;
    return { in[column].lines, in[column].lines_end };
}

float t_layout::place(const t_document& document, const t_line& line, int i) {
    if (line.shaped >= 0) {
        const shaping::t_layout& all = shape(document, shaped[line.shaped]);
        return line.x + all.place(shaped_line(all, line), clamp(i, line.begin, line.end) - shaped[line.shaped].begin);
    }
    if (line.pieces == line.pieces_end)
        return line.x + width_of(face(0, code).font, document.text, line.begin, clamp(i, line.begin, line.end));
    int n = line.pieces;
    while (n + 1 < line.pieces_end && pieces[n + 1].begin <= i)
        n++;
    const t_piece& piece = pieces[n];
    if (i <= piece.begin || i >= piece.end)
        return i <= piece.begin ? piece.x : piece.x + piece.width;
    const float around = piece.run >= 0 && has(document.runs[piece.run].style, code) ? code_room() : 0.f;
    return smaller(piece.x + around + width_of(face(document, line, piece).font, document.text, piece.begin, i), piece.x + piece.width);
}

int t_layout::at(const t_document& document, const t_line& line, float x, int* under) {
    const std::string& text = document.text;
    const auto after = [&](int i, int end) { return smaller(accessibility::word_at(text, i, true).second, end); };
    *under = line.begin;
    if (line.begin == line.end)
        return line.begin;
    if (line.shaped >= 0) {
        const shaping::t_layout& all = shape(document, shaped[line.shaped]);
        const float found = all.at(shaped_line(all, line), x - line.x) + shaped[line.shaped].begin;
        int i = line.begin;
        while (after(i, line.end) < line.end && after(i, line.end) <= found)
            i = after(i, line.end);
        *under = i;
        const int next = after(i, line.end);
        return found - i < next - found ? i : next;
    }
    int from = line.begin, to = line.end;
    float left = line.x;
    const t_typeface* font = face(0, code).font;
    if (line.pieces < line.pieces_end) {
        int n = line.pieces;
        while (n + 1 < line.pieces_end && pieces[n + 1].x <= x)
            n++;
        const t_piece& piece = pieces[n];
        from = piece.begin, to = piece.end, left = piece.x;
        font = face(document, line, piece).font;
        if (piece.run == tab_run) {
            *under = from;
            return x < piece.x + piece.width * 0.5f ? from : to;
        }
        if (piece.run >= 0) {
            const t_run& run = document.runs[piece.run];
            left += has(run.style, code) ? code_room() : 0.f;
            if (run.picture >= 0) // all of it or nothing, it may only be a word that's shown for it
                for (const t_picture& picture : pictures)
                    if (picture.link == run.picture && picture.there()) {
                        *under = from;
                        return x < piece.x + piece.width * 0.5f ? from : to;
                    }
        }
    }
    for (int i = from; i < to; ) {
        const int next = after(i, to);
        const float width = width_of(font, text, i, next);
        *under = i;
        if (x < left + width * 0.5f)
            return i;
        if (x < left + width)
            return next;
        left += width;
        i = next;
    }
    return to;
}

const std::vector<t_vec2>& t_layout::parts(const t_document& document, const t_line& line, int from, int to) {
    parts_found.clear();
    from = larger(from, line.begin), to = smaller(to, line.end);
    if (from >= to)
        return parts_found;
    if (line.shaped < 0) {
        parts_found.push_back({ place(document, line, from), place(document, line, to) });
        return parts_found;
    }
    const shaping::t_layout& all = shape(document, shaped[line.shaped]);
    const shaping::t_line& in = shaped_line(all, line);
    from -= shaped[line.shaped].begin, to -= shaped[line.shaped].begin;
    for (int n = in.parts; n < in.parts_end; n++) {
        const shaping::t_part& part = all.parts[n];
        const int first = larger(from, part.begin), last = smaller(to, part.end);
        if (last <= first)
            continue;
        const float each = (part.right - part.left) / (part.end - part.begin);
        const float left = line.x + (part.back ? part.right - (last - part.begin) * each : part.left + (first - part.begin) * each), right = left + (last - first) * each;
        if (!parts_found.empty() && left < parts_found.back().y + 0.01f)
            parts_found.back().y = right;
        else
            parts_found.push_back({ left, right });
    }
    return parts_found;
}
