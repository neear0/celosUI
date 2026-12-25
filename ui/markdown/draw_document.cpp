#include "view.h"
#include <algorithm>

// what a document looks like: its lines with what's under and behind them, block by block. where they are is in t_layout

using namespace celosia;
using namespace celosia::markdown;

namespace {
    bool is_in(const t_document& document, int place, int in) {
        while (place > in)
            place = document.places[place].parent;
        return place == in;
    }

    struct t_colors { // of this frame
        t_rgba text, heading, link[3], link_line, code, code_fill, block, quote, marker, line, selection;
        t_rgba words[(int)code::e_kind::count];
        t_colors(const style::t_look::t_markdown& look, const style::t_look::t_code& of) : text(look.text), heading(look.heading), link{ look.link.idle, look.link.hovered, look.link.held },
            link_line(look.link_line), code(look.code), code_fill(look.code_fill), block(look.block), quote(look.quote), marker(look.marker), line(look.line), selection(look.selection),
            words{ block, of.keyword, of.type, of.function, of.text, of.value, of.comment, of.special } {} // in the order of code::e_kind
    };

    struct t_drawer : t_drawing {
        const t_document& document;
        const std::vector<t_about>& known;
        t_layout& all;
        const style::t_look::t_markdown& look = style::themes::active.markdown;
        const t_colors colors = t_colors(look, style::themes::active.code);
        const float scale = style::scale;

        t_drawer(t_view& view, const t_drawing& drawing) : t_drawing(drawing), document(view.document), known(view.about), all(view.layout()) {}

        float pixels(float size) const { return larger(1.f, rounded(size * scale)); }

        void lines(int first, int last, bool quoted, e_block kind) {
            for (int n = first_line(first, last); n < last && pos.y + all.lines[n].y < clip.max.y; n++)
                line(all.lines[n], n + 1 < last || goes_on, quoted, kind);
        }
        int first_line(int first, int last) const { // that shows
            const auto begin = all.lines.begin();
            return (int)(std::partition_point(begin + first, begin + last, [top = clip.min.y - pos.y](const t_line& line) { return line.y + line.height <= top; }) - begin);
        }

        void line(const t_line& line, bool more, bool quoted, e_block kind) {
            const float y = pos.y + line.y;
            const bool html = kind == e_block::html;
            for (int n = line.pieces; n < line.pieces_end; n++)
                if (const t_piece& piece = all.pieces[n]; piece.run >= 0 && document.runs[piece.run].style & e_style::code) {
                    const t_face& face = all.face(document, line, piece);
                    const float top = y + line.baseline - face.baseline;
                    drawlist->fill_rect(t_vec2(pos.x + piece.x, top), t_vec2(pos.x + piece.x + piece.width, top + face.size), colors.code_fill, whole(style::general::rounding * 0.75f));
                }
            if (about && about->marks)
                draw_marks(line, y);
            const bool selected = from < to && from <= line.end && to > line.begin;
            if (selected) {
                const float between = more ? rounded((html || kind == e_block::code ? look.code_line_gap : kind == e_block::table ? 0.f : look.line_gap) * scale) : 0.f;
                const auto mark = [&](float left, float right) { drawlist->fill_rect(t_vec2(pos.x + left, y), t_vec2(pos.x + right, y + line.height + (to > line.end ? between : 0.f)), colors.selection); };
                float end = line.x + line.width;
                for (const t_vec2& part : all.parts(document, line, from, to)) {
                    mark(part.x, part.y);
                    end = part.y;
                }
                if (to > line.end && line.shaped < 0) // on to the next one
                    mark(end, end + whole(line.height * 0.25f));
            }
            const t_vec4 cut(clip.min.x, clip.min.y, clip.max.x, clip.max.y);
            const char* const text = document.text.data();
            const resources::shaping::t_layout* const shaped = line.shaped >= 0 ? &all.shape(document, all.shaped[line.shaped]) : nullptr;
            const auto draw = [&](const t_face& face, float x, t_rgba color, int begin, int end, int part, int part_end) {
                const t_vec2 at(pos.x + x, y + line.baseline - face.baseline);
                if (shaped)
                    resources::shaping::draw_parts(drawlist, face.font, t_vec2(pos.x + line.x, at.y), color, cut, *shaped, all.shaped_line(*shaped, line), part, part_end);
                else if (end > begin)
                    drawlist->text(at, color, text + begin, text + end, { face.font, face.size });
            };
            const bool colored = about && about->parts && !about->parts->empty();
            if (line.pieces == line.pieces_end) {
                const t_face& face = all.face(0, e_style::code);
                const resources::shaping::t_line* const whole = shaped ? &all.shaped_line(*shaped, line) : nullptr;
                const t_rgba color = html ? colors.quote : colors.block;
                if (whole && colored)
                    for (int part = whole->parts; part < whole->parts_end; part++)
                        draw(face, line.x, colors.words[(int)kind_at(all.shaped[line.shaped].begin + shaped->parts[part].begin)], 0, 0, part, part + 1);
                else if (colored)
                    draw_words(face, line.x, y + line.baseline - face.baseline, line.begin, line.end);
                else if (line.end > line.begin)
                    draw(face, line.x, color, line.begin, line.end, whole ? whole->parts : 0, whole ? whole->parts_end : 0);
                return;
            }
            for (int n = line.pieces; n < line.pieces_end; n++) {
                const t_piece& piece = all.pieces[n];
                const t_face& face = all.face(document, line, piece);
                if (piece.run == tab_run)
                    continue;
                if (piece.run < 0) {
                    if (colored)
                        draw_words(face, piece.x, y + line.baseline - face.baseline, piece.begin, piece.end);
                    else
                        draw(face, piece.x, html ? colors.quote : colors.block, piece.begin, piece.end, 0, 0);
                    continue;
                }
                const t_run& run = document.runs[piece.run];
                const float left = pos.x + piece.x, right = left + piece.width, base = y + line.baseline;
                if (run.picture >= 0 && picture(run, left, right, base, selected && to > piece.begin && from < piece.end))
                    continue;
                const int link = run.link >= 0 ? run.link : run.picture;
                const auto on = [&](int stop) { return stop >= 0 && all.stops[stop].link == link; };
                const bool under_mouse = link >= 0 && on(hovered), pressed = link >= 0 && on(held);
                const t_rgba color = link >= 0 ? colors.link[pressed ? 2 : under_mouse ? 1 : 0] : run.style & e_style::code ? colors.code : line.level > 0 ? colors.heading : quoted ? colors.quote : colors.text;
                draw(face, piece.x + (run.style & e_style::code ? rounded(look.code_gap * scale) : 0.f), color, piece.begin, piece.end, piece.part, piece.part_end);
                const float thickness = pixels(1.f);
                if (link >= 0)
                    drawlist->fill_rect(t_vec2(left, base + pixels(2.f)), t_vec2(right, base + pixels(2.f) + thickness), under_mouse || pressed ? color : colors.link_line);
                if (run.style & struck) {
                    const float middle = whole(base - face.size * 0.22f);
                    drawlist->fill_rect(t_vec2(left, middle), t_vec2(right, middle + thickness), color);
                }
            }
        }

        // code

        const t_about* about = nullptr; // the block that's drawn now, null for one that isn't code
        bool goes_on = false;           // it's on a sheet and not the last one
        int moved = 0;                  // from a place in the document to the one in what it's about
        size_t next_part = 0, next_mark = 0; // the first ones that don't end before what's drawn, it goes from the top to the bottom

        void begin_code(int b, int first_line) {
            const t_box& box = all.boxes[b];
            about = b < (int)known.size() && first_line < box.lines_end ? &known[b] : nullptr;
            if (!about)
                return;
            moved = about->source - document.blocks[b].begin;
            const int at = all.lines[first_line].begin + moved;
            const auto first = [at](const auto* list) { return list ? (size_t)(std::partition_point(list->begin(), list->end(), [at](const auto& one) { return one.end <= at; }) - list->begin()) : 0; };
            next_part = first(about->parts), next_mark = first(about->marks);
        }

        code::e_kind kind_at(int place) const {
            const std::vector<code::t_part>& parts = *about->parts;
            const auto part = std::partition_point(parts.begin(), parts.end(), [at = place + moved](const code::t_part& one) { return one.end <= at; });
            return part != parts.end() && part->begin <= place + moved ? part->kind : code::e_kind::plain;
        }

        void draw_signs(const t_rect& rect, const t_box& box) { // behind the lines of code that's a diff, by what they begin with
            const float gap = rounded(look.code_line_gap * scale), above = whole(gap * 0.5f), edge = pixels(1.f);
            for (int n = first_line(box.lines, box.lines_end); n < box.lines_end && pos.y + all.lines[n].y - above < clip.max.y; n++) {
                const t_line& line = all.lines[n];
                const int begins = line.begin > 0 ? (int)document.text.rfind('\n', line.begin - 1) + 1 : 0; // it can go on from the one before
                const char sign = document.text[begins];
                if ((sign == '+' || sign == '-') && kind_at(begins) != code::e_kind::comment) // --- and +++ before the names are
                    drawlist->fill_rect(t_vec2(rect.min.x + edge, pos.y + line.y - above), t_vec2(rect.max.x - edge, pos.y + line.y + line.height + gap - above), sign == '-' ? style::themes::active.diff.removed : style::themes::active.diff.added);
            }
        }

        void draw_words(const t_face& face, float x, float y, int begin, int end) { // from the left, each in its color
            const std::vector<code::t_part>& parts = *about->parts;
            const char* const text = document.text.data();
            for (int at = begin; at < end; ) {
                while (next_part < parts.size() && parts[next_part].end - moved <= at)
                    next_part++;
                int until = end;
                t_rgba color = colors.block;
                if (next_part < parts.size()) {
                    const code::t_part& part = parts[next_part];
                    const bool in = part.begin - moved <= at;
                    until = smaller(end, (in ? part.end : part.begin) - moved);
                    color = in ? colors.words[(int)part.kind] : color;
                }
                float width = 0.f;
                bool says = until == end;
                for (int i = at; i < until && until < end; ) { // where the next one goes
                    unsigned int c = (unsigned char)text[i];
                    i += c < 0x80 && (unsigned char)text[i + 1] < 0xE0 ? 1 : resources::fonts::next(text + i, text + until, &c);
                    width += face.font->advance(c);
                    says |= c != ' ';
                }
                if (says)
                    drawlist->text(t_vec2(pos.x + x, y), color, text + at, text + until, { face.font, face.size });
                x += width;
                at = until;
            }
        }

        void draw_marks(const t_line& line, float y) { // behind the words that stand out
            const std::vector<code::t_span>& marks = *about->marks;
            while (next_mark < marks.size() && marks[next_mark].end - moved <= line.begin)
                next_mark++;
            const style::t_look::t_diff& look_diff = style::themes::active.diff;
            for (size_t i = next_mark; i < marks.size() && marks[i].begin - moved < line.end; i++)
                for (const t_vec2& part : all.parts(document, line, marks[i].begin - moved, marks[i].end - moved))
                    drawlist->fill_rect(t_vec2(pos.x + part.x, y), t_vec2(pos.x + part.y, y + line.height), about->sign < 0 ? look_diff.removed_words : look_diff.added_words, whole(style::general::rounding * 0.5f));
        }

        void draw_numbers(int b) { // and the signs before the lines, where they begin
            const t_box& box = all.boxes[b];
            const t_face& face = all.face(0, e_style::code);
            const style::t_look::t_diff& look_diff = style::themes::active.diff;
            const bool wrong = about->sign == t_about::wrong;
            const t_rgba sign_color = about->sign < 0 || wrong ? look_diff.minus : look_diff.plus, number_color = wrong ? sign_color : (t_rgba)look_diff.number;
            const std::vector<int>* const begins = about->lines;
            const float digit = face.font->advance('0');
            int source = -1;
            for (int n = first_line(box.lines, box.lines_end); n < box.lines_end && pos.y + all.lines[n].y < clip.max.y; n++) {
                const t_line& line = all.lines[n];
                if (line.begin > document.blocks[b].begin && document.text[line.begin - 1] != '\n') // it goes on from the one before
                    continue;
                const float y = pos.y + line.y + line.baseline - face.baseline;
                if (begins && all.sheet.digits > 0) {
                    source = source < 0 ? (int)(std::upper_bound(begins->begin(), begins->end(), line.begin + moved) - begins->begin()) - 1 : source + 1;
                    char text[16];
                    const int length = snprintf(text, sizeof(text), "%d", about->number + source);
                    drawlist->text(t_vec2(pos.x + all.numbers_end - digit * length, y), number_color, text, text + length, { face.font, face.size });
                }
                if (about->sign != 0 && !wrong)
                    drawlist->text(t_vec2(pos.x + all.signs, y), sign_color, about->sign < 0 ? "-" : "+", nullptr, { face.font, face.size });
            }
        }

        bool picture(const t_run& run, float left, float right, float base, bool selected) {
            const t_picture* found = nullptr;
            for (const t_picture& picture : all.pictures)
                if (picture.link == run.picture)
                    found = &picture;
            if (!found || !found->there())
                return false;
            const t_rect rect(left, base - whole(found->size.y * (right - left) / found->size.x), right, base);
            const t_texture texture = found->texture ? found->texture : all.read(found->file, rect.size() * ui::framebuffer_scale).texture;
            if (texture)
                drawlist->image(texture, rect.min, rect.max, t_vec2(0.f, 0.f), t_vec2(1.f, 1.f), t_color(1.f, 1.f, 1.f, style::opacity), (float)style::general::rounding);
            else // it's being read
                drawlist->fill_rect(rect.min, rect.max, style::themes::active.picture.fill, (float)style::general::rounding);
            if (selected)
                drawlist->fill_rect(rect.min, rect.max, colors.selection, (float)style::general::rounding);
            return true;
        }

        void marker(const t_block& block, const t_box& box, int p) { // of an item, on the height of its first line
            const t_place& place = document.places[p];
            const t_face& face = all.face(0, 0);
            float base = box.y + face.baseline;
            if (box.lines < box.lines_end)
                base = all.lines[box.lines].y + all.lines[box.lines].baseline;
            if (block.kind == e_block::rule)
                base = box.y + face.size * 0.35f;
            base += pos.y;
            const float side = all.indents[p] - pixels(8.f); // where it ends
            const auto x = [&](float from_side) { return pos.x + (box.back ? all.width - from_side : from_side); };
            const float middle = base - whole(face.size * 0.3f);
            if (place.task != t_place::no_task) {
                const float size = rounded(face.size * 0.8f), left = box.back ? x(side) : x(side) - size, top = rounded(middle - size * 0.5f);
                const t_rect rect(left, top, left + size, top + size);
                const style::t_look::t_checkbox& box_look = style::themes::active.checkbox;
                const bool done = place.task == t_place::done;
                drawlist->rect(rect.min, rect.max, done ? box_look.border_on : box_look.border.idle, (float)smaller(style::general::rounding, 3), pixels(1.f));
                if (done) {
                    const t_vec2 points[] = { rect.min + t_vec2(size * 0.24f, size * 0.52f), rect.min + t_vec2(size * 0.43f, size * 0.71f), rect.min + t_vec2(size * 0.77f, size * 0.31f) };
                    drawlist->polyline(points, 3, box_look.mark, larger(1.f, 1.6f * scale));
                }
                return;
            }
            if (place.marker == '.' || place.marker == ')') {
                char number[16];
                const int length = snprintf(number, sizeof(number), box.back ? ".%d" : "%d.", place.number);
                const float width = render::text::size(number, number + length, face.font).x;
                drawlist->text(t_vec2(box.back ? x(side) : x(side) - width, base - face.baseline), colors.marker, number, number + length, { face.font, face.size });
                return;
            }
            int depth = 0;
            for (int in = place.parent; in >= 0; in = document.places[in].parent)
                depth += !document.places[in].quote;
            const float radius = larger(1.5f, face.size * (depth == 0 ? 0.15f : 0.14f));
            const t_vec2 center(x(side - radius), middle);
            if (depth == 0)
                drawlist->fill_circle(center, radius, colors.marker);
            else if (depth == 1)
                drawlist->circle(center, radius, colors.marker, larger(1.f, scale));
            else
                drawlist->fill_rect(whole(center - t_vec2(radius, radius) * 0.9f), whole(center + t_vec2(radius, radius) * 0.9f), colors.marker);
        }

        void block(int b) {
            const t_block& block = document.blocks[b];
            const t_box& box = all.boxes[b];
            bool quoted = false;
            for (int p = block.place; p >= 0; p = document.places[p].parent) {
                const t_place& place = document.places[p];
                if (!place.quote) {
                    if (p >= box.places)
                        marker(block, box, p);
                    continue;
                }
                quoted = true;
                const float side = place.parent >= 0 ? all.indents[place.parent] : 0.f, width = pixels(look.quote_width);
                const float left = pos.x + (box.back ? all.width - side - width : side);
                const float top = b > 0 && is_in(document, document.blocks[b - 1].place, p) ? all.boxes[b - 1].y + all.boxes[b - 1].height : box.y; // it goes on from the one before
                drawlist->fill_rect(t_vec2(left, pos.y + top), t_vec2(left + width, pos.y + box.y + box.height), look.quote_bar);
            }
            const t_rect rect(pos.x + box.x, pos.y + box.y, pos.x + box.x + box.width, pos.y + box.y + box.height);
            switch (block.kind) {
            case e_block::rule:
                drawlist->fill_rect(rect.min, rect.max, colors.line);
                break;
            case e_block::code: {
                begin_code(b, first_line(box.lines, box.lines_end));
                if (all.sheet.on) {
                    if (about && about->sign != 0)
                        drawlist->fill_rect(rect.min, rect.max, about->sign < 0 || about->sign == t_about::wrong ? style::themes::active.diff.removed : style::themes::active.diff.added);
                    if (about)
                        draw_numbers(b);
                    goes_on = b + 1 < (int)document.blocks.size();
                    lines(box.lines, box.lines_end, quoted, block.kind);
                    about = nullptr;
                    break;
                }
                const float rounding = (float)style::general::rounding;
                drawlist->fill_rect(rect.min, rect.max, look.block_fill, rounding);
                drawlist->rect(rect.min, rect.max, look.block_border, rounding, pixels(1.f));
                if (const std::string_view language = document.language(block); box.header > 0.f) {
                    t_typeface* const font = style::themes::active.fonts.small_text.get();
                    const float edge = rounded(look.block_padding * scale), height = resources::fonts::line_height(font);
                    drawlist->text(rect.min + t_vec2(edge, whole((edge + box.header - height) * 0.5f)), look.language, language.data(), language.data() + language.size(), { font, height });
                }
                if (about && about->sign == t_about::by_line)
                    draw_signs(rect, box);
                lines(box.lines, box.lines_end, quoted, block.kind);
                about = nullptr;
                break;
            }
            case e_block::fold: {
                const style::t_look::t_diff& look_diff = style::themes::active.diff;
                const t_face& face = all.face(0, e_style::code);
                drawlist->fill_rect(rect.min, rect.max, look_diff.fold.get(box.stops < box.stops_end && hovered == box.stops, box.stops < box.stops_end && held == box.stops));
                drawlist->text(t_vec2(pos.x + box.x + all.code_begins, whole(rect.center().y - face.size * 0.5f)), look_diff.fold_text, fold_text(block), nullptr, { face.font, face.size });
                break;
            }
            case e_block::table: {
                const int columns = block.columns_end - block.columns;
                for (int row = 0; row < block.rows; row++) {
                    const t_row& at = all.rows[box.rows + row];
                    if (pos.y + at.y >= clip.max.y || pos.y + at.y + at.height <= clip.min.y)
                        continue;
                    for (int column = 0; column < columns; column++) {
                        const t_column& in = all.columns[box.columns + row * columns + column];
                        lines(in.lines, in.lines_end, quoted, block.kind);
                    }
                    const float y = pos.y + at.y + at.height, thickness = pixels(row == 0 ? 2.f : 1.f);
                    if (row + 1 < block.rows || block.rows == 1)
                        drawlist->fill_rect(t_vec2(rect.min.x, y - thickness), t_vec2(rect.max.x, y), colors.line);
                }
                break;
            }
            default: lines(box.lines, box.lines_end, quoted, block.kind); break;
            }
        }
    };
}

void celosia::markdown::draw(t_view& view, int first, int last, const t_drawing& drawing) {
    t_drawer drawer(view, drawing);
    for (int b = first; b < last; b++) {
        for (const auto& [block, node] : view.nodes)
            if (block == b)
                accessibility::drawing(node);
        drawer.block(b);
    }
    accessibility::drawing();
}

void celosia::markdown::draw_copy(t_drawlist* drawlist, const t_rect& rect, bool hovered, bool held, bool copied, float shows) {
    const style::t_look::t_icon_button& look = style::themes::active.icon_button;
    const style::scoped faded(style::opacity, style::opacity * shows);
    const float scale = style::scale, size = rounded(rect.width() * 0.5f), thickness = larger(1.f, 1.2f * scale), rounding = 2.f * scale;
    const t_vec2 at = whole(rect.center() - t_vec2(size, size) * 0.5f);
    drawlist->fill_rect(rect.min, rect.max, style::themes::active.markdown.block_fill, (float)style::general::rounding); // it can be over the code
    drawlist->fill_rect(rect.min, rect.max, look.fill.get(hovered, held), (float)style::general::rounding);
    const t_rgba color = copied ? style::t_tone(style::tones::accent) : look.icon.get(hovered, held);
    if (copied) {
        const t_vec2 points[] = { at + t_vec2(size * 0.05f, size * 0.55f), at + t_vec2(size * 0.36f, size * 0.86f), at + t_vec2(size * 0.95f, size * 0.18f) };
        drawlist->polyline(points, 3, color, thickness * 1.3f);
        return;
    }
    const float side = rounded(size * 0.7f);
    drawlist->rect(at + t_vec2(size - side, 0.f), at + t_vec2(size, side), color, rounding, thickness);
    const t_rect front(at + t_vec2(0.f, size - side), at + t_vec2(side, size));
    drawlist->fill_rect(front.min, front.max, style::themes::active.markdown.block_fill, rounding);
    drawlist->fill_rect(front.min, front.max, look.fill.get(hovered, held), rounding);
    drawlist->rect(front.min, front.max, color, rounding, thickness);
}
