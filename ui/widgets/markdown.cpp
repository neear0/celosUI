#include "../ui.h"
#include "../markdown/document_layout.h"
#include <algorithm>

// markdown(): reads the text (markdown/read.cpp), says where all of it goes (markdown/document_layout.cpp) and draws what shows. both are
// kept, so a frame in which nothing changed only draws, and a text that got longer goes on where it was. what's selected is by
// places in t_document::text, of one view at a time

using namespace celosia;
using namespace celosia::markdown;

namespace {
    struct t_view {
        t_document document;
        t_layout shown, measured; // the second one is for layout::measure(), there it can have another width
        double last_used = 0.0;
        int keyboard = -1;        // the stop it's on
        int copied = -1;          // the block whose code was last
        double copied_at = 0.0;
    };
    std::unordered_map<t_id, t_view> views;
    const double keep = 10.0;     // seconds one that isn't drawn stays, a list has many of them
    double checked = 0.0;

    struct t_selection {
        t_id view = 0;
        int cursor = 0, anchor = 0;
        int unit = 1;                   // dragging selects letters, words (2) or paragraphs (3)
        int unit_from = 0, unit_to = 0; // the one that was clicked
        size_t says = 0;                // its hash, another text that comes in its place isn't selected
        int from() const { return ImMin(cursor, anchor); }
        int to() const { return ImMax(cursor, anchor); }
        size_t hash(const t_document& in) const { return std::hash<std::string_view>()(std::string_view(in.text).substr(from(), to() - from())); }
    } selection;

    void forget() {
        if (ui::time - checked < 1.0)
            return;
        checked = ui::time;
        std::erase_if(views, [](const auto& entry) { return ui::time - entry.second.last_used > (entry.first == selection.view ? 600.0 : keep); });
    }

    bool is_in(const t_document& document, int place, int in) {
        while (place > in)
            place = document.places[place].parent;
        return place == in;
    }

    std::string marker_of(const t_place& place, bool to_copy) { // what's before it, the way it's typed or the way it's read out loud
        std::string out = place.quote ? to_copy ? ">" : "" : place.marker == '.' || place.marker == ')' ? std::to_string(place.number) + place.marker : to_copy ? "-" : "\xE2\x80\xA2"; // a bullet
        if (to_copy && place.task != t_place::no_task)
            out += place.task == t_place::done ? " [x]" : " [ ]";
        if (!out.empty())
            out += ' ';
        return out;
    }

    // what's selected the way it would be typed: with the bullets and numbers of what begins in it, and tabs between the cells of a table
    std::string copy(const t_document& document, int from, int to) {
        std::string out;
        int block = (int)(std::partition_point(document.blocks.begin(), document.blocks.end(), [from](const t_block& b) { return b.end < from; }) - document.blocks.begin());
        const int first = block;
        const bool several = first < (int)document.blocks.size() && document.blocks[first].end < to;
        for (int places = 0; block < (int)document.blocks.size() && document.blocks[block].begin <= to; block++) {
            const t_block& b = document.blocks[block];
            if (block == first) // the ones before it began there
                for (int i = 0; i < block; i++)
                    places = ImMax(places, document.blocks[i].place + 1);
            else
                out += b.gap ? "\n\n" : "\n";
            std::string before, further; // of its first line, and the ones after that
            if (several && from <= b.begin)
                for (int p = b.place; p >= 0; p = document.places[p].parent) {
                    const t_place& place = document.places[p];
                    const std::string marker = marker_of(place, true);
                    further.insert(0, place.quote ? marker : std::string(marker.size(), ' '));
                    before.insert(0, place.quote || p >= places ? marker : std::string(marker.size(), ' '));
                }
            places = ImMax(places, b.place + 1);
            out += before;
            std::string_view says = std::string_view(document.text).substr(ImMax(from, b.begin), ImMin(to, b.end) - ImMax(from, b.begin));
            for (; !says.empty(); ) { // line by line, without what stands for pictures
                const size_t end = ImMin(says.find('\n'), says.size());
                const std::string_view line = says.substr(0, end);
                for (size_t i = 0; i < line.size(); i++)
                    if (line.substr(i, no_description.size()) == no_description)
                        i += no_description.size() - 1;
                    else
                        out += line[i];
                if (end == says.size())
                    break;
                out += '\n';
                out += further;
                says.remove_prefix(end + 1);
            }
            if (b.kind == e_block::rule && b.begin < to && from <= b.begin)
                out += "---";
        }
        return out;
    }

    void say(const t_document& document, int begin, int end, bool lines, std::string* to) { // for a screen reader
        const std::string_view text = std::string_view(document.text).substr(begin, end - begin);
        for (size_t i = 0; i < text.size(); i++)
            if (text.substr(i, no_description.size()) == no_description)
                i += no_description.size() - 1;
            else
                *to += text[i] == '\n' && !lines ? ' ' : text[i];
    }

    std::pair<int, int> text_of(const t_document& document, const t_stop& stop) { // a link's
        const t_block& block = document.blocks[stop.block];
        const bool table = block.kind == e_block::table;
        const int cells = block.rows * (block.columns_end - block.columns), end = table ? document.cells[block.cells + cells - 1].runs_end : block.runs_end;
        int from = table ? document.cells[block.cells].runs : block.runs;
        const auto in = [&](int run) { return document.runs[run].link == stop.link || document.runs[run].picture == stop.link; };
        while (from < end && !in(from))
            from++;
        if (from == end)
            return { block.begin, block.begin };
        int to = from;
        while (to + 1 < end && in(to + 1))
            to++;
        return { document.runs[from].begin, document.runs[to].end };
    }

    std::string slug(std::string_view heading) { // what github calls it in a link
        std::string out;
        for (const char c : heading) {
            if (c >= 'A' && c <= 'Z')
                out += (char)(c + 32);
            else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || (unsigned char)c >= 0x80)
                out += c;
            else if (c == ' ')
                out += '-';
        }
        return out;
    }

    struct t_colors { // of this frame
        t_rgba text, heading, link[3], link_line, code, code_fill, block, quote, marker, line, selection;
        explicit t_colors(const style::t_look::t_markdown& look) : text(look.text), heading(look.heading), link{ look.link.idle, look.link.hovered, look.link.held }, link_line(look.link_line), code(look.code),
            code_fill(look.code_fill), block(look.block), quote(look.quote), marker(look.marker), line(look.line), selection(look.selection) {}
    };

    struct t_drawer {
        const t_document& document;
        t_layout& all;
        t_drawlist* drawlist;
        t_vec2 pos;
        t_rect clip;
        int from, to;         // selected
        int hovered, held;    // stops, -1 for none
        const style::t_look::t_markdown& look = style::themes::active.markdown;
        const t_colors colors = t_colors(look);
        const float scale = style::scale;

        float pixels(float size) const { return ImMax(1.f, IM_ROUND(size * scale)); }

        void lines(int first, int last, bool quoted, e_block kind) {
            const float top = clip.Min.y - pos.y, bottom = clip.Max.y - pos.y;
            const auto begin = all.lines.begin();
            first = (int)(std::partition_point(begin + first, begin + last, [top](const t_line& line) { return line.y + line.height <= top; }) - begin);
            for (int n = first; n < last && all.lines[n].y < bottom; n++)
                line(all.lines[n], n + 1 < last, quoted, kind);
        }

        void line(const t_line& line, bool more, bool quoted, e_block kind) {
            const float y = pos.y + line.y;
            const bool html = kind == e_block::html;
            for (int n = line.pieces; n < line.pieces_end; n++)
                if (const t_piece& piece = all.pieces[n]; piece.run >= 0 && document.runs[piece.run].style & code) {
                    const t_face& face = all.face(document, line, piece);
                    const float top = y + line.baseline - face.baseline;
                    drawlist->AddRectFilled(t_vec2(pos.x + piece.x, top), t_vec2(pos.x + piece.x + piece.width, top + face.size), colors.code_fill, IM_TRUNC(style::general::rounding * 0.75f));
                }
            const bool selected = from < to && from <= line.end && to > line.begin;
            if (selected) {
                const float between = more ? IM_ROUND((html || kind == e_block::code ? look.code_line_gap : kind == e_block::table ? 0.f : look.line_gap) * scale) : 0.f;
                const auto mark = [&](float left, float right) { drawlist->AddRectFilled(t_vec2(pos.x + left, y), t_vec2(pos.x + right, y + line.height + (to > line.end ? between : 0.f)), colors.selection); };
                float end = line.x + line.width;
                for (const t_vec2& part : all.parts(document, line, from, to)) {
                    mark(part.x, part.y);
                    end = part.y;
                }
                if (to > line.end && line.shaped < 0) // on to the next one
                    mark(end, end + IM_TRUNC(line.height * 0.25f));
            }
            const t_vec4 cut(clip.Min.x, clip.Min.y, clip.Max.x, clip.Max.y);
            const char* const text = document.text.data();
            const resources::shaping::t_layout* const shaped = line.shaped >= 0 ? &all.shape(document, all.shaped[line.shaped]) : nullptr;
            const auto draw = [&](const t_face& face, float x, t_rgba color, int begin, int end, int part, int part_end) {
                const t_vec2 at(pos.x + x, y + line.baseline - face.baseline);
                if (shaped)
                    resources::shaping::draw_parts(drawlist, face.font, t_vec2(pos.x + line.x, at.y), color, cut, *shaped, all.shaped_line(*shaped, line), part, part_end);
                else if (end > begin)
                    drawlist->AddText(face.font, face.size, at, color, text + begin, text + end);
            };
            if (line.pieces == line.pieces_end) {
                const resources::shaping::t_line* const whole = shaped ? &all.shaped_line(*shaped, line) : nullptr;
                if (line.end > line.begin)
                    draw(all.face(0, code), line.x, html ? colors.quote : colors.block, line.begin, line.end, whole ? whole->parts : 0, whole ? whole->parts_end : 0);
                return;
            }
            for (int n = line.pieces; n < line.pieces_end; n++) {
                const t_piece& piece = all.pieces[n];
                const t_face& face = all.face(document, line, piece);
                if (piece.run == tab_run)
                    continue;
                if (piece.run < 0) {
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
                const t_rgba color = link >= 0 ? colors.link[pressed ? 2 : under_mouse ? 1 : 0] : run.style & code ? colors.code : line.level > 0 ? colors.heading : quoted ? colors.quote : colors.text;
                draw(face, piece.x + (run.style & code ? IM_ROUND(look.code_gap * scale) : 0.f), color, piece.begin, piece.end, piece.part, piece.part_end);
                const float thickness = pixels(1.f);
                if (link >= 0)
                    drawlist->AddRectFilled(t_vec2(left, base + pixels(2.f)), t_vec2(right, base + pixels(2.f) + thickness), under_mouse || pressed ? color : colors.link_line);
                if (run.style & struck) {
                    const float middle = IM_TRUNC(base - face.size * 0.22f);
                    drawlist->AddRectFilled(t_vec2(left, middle), t_vec2(right, middle + thickness), color);
                }
            }
        }

        bool picture(const t_run& run, float left, float right, float base, bool selected) {
            const t_picture* found = nullptr;
            for (const t_picture& picture : all.pictures)
                if (picture.link == run.picture)
                    found = &picture;
            if (!found || !found->texture)
                return false;
            const t_rect rect(left, base - IM_TRUNC(found->size.y * (right - left) / found->size.x), right, base);
            drawlist->AddImageRounded(found->texture, rect.Min, rect.Max, t_vec2(0.f, 0.f), t_vec2(1.f, 1.f), t_color(1.f, 1.f, 1.f, style::opacity), (float)style::general::rounding);
            if (selected)
                drawlist->AddRectFilled(rect.Min, rect.Max, colors.selection, (float)style::general::rounding);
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
            const float middle = base - IM_TRUNC(face.size * 0.3f);
            if (place.task != t_place::no_task) {
                const float size = IM_ROUND(face.size * 0.8f), left = box.back ? x(side) : x(side) - size, top = IM_ROUND(middle - size * 0.5f);
                const t_rect rect(left, top, left + size, top + size);
                const style::t_look::t_checkbox& box_look = style::themes::active.checkbox;
                const bool done = place.task == t_place::done;
                drawlist->AddRect(rect.Min, rect.Max, done ? box_look.border_on : box_look.border.idle, (float)ImMin(style::general::rounding, 3), 0, pixels(1.f));
                if (done) {
                    const t_vec2 points[] = { rect.Min + t_vec2(size * 0.24f, size * 0.52f), rect.Min + t_vec2(size * 0.43f, size * 0.71f), rect.Min + t_vec2(size * 0.77f, size * 0.31f) };
                    drawlist->AddPolyline(points, 3, box_look.mark, 0, ImMax(1.f, 1.6f * scale));
                }
                return;
            }
            if (place.marker == '.' || place.marker == ')') {
                char number[16];
                const int length = snprintf(number, sizeof(number), box.back ? ".%d" : "%d.", place.number);
                const float width = render::text::size(number, number + length, face.font).x;
                drawlist->AddText(face.font, face.size, t_vec2(box.back ? x(side) : x(side) - width, base - face.baseline), colors.marker, number, number + length);
                return;
            }
            int depth = 0;
            for (int in = place.parent; in >= 0; in = document.places[in].parent)
                depth += !document.places[in].quote;
            const float radius = ImMax(1.5f, face.size * (depth == 0 ? 0.15f : 0.14f));
            const t_vec2 center(x(side - radius), middle);
            if (depth == 0)
                drawlist->AddCircleFilled(center, radius, colors.marker);
            else if (depth == 1)
                drawlist->AddCircle(center, radius, colors.marker, 0, ImMax(1.f, scale));
            else
                drawlist->AddRectFilled(ImTrunc(center - t_vec2(radius, radius) * 0.9f), ImTrunc(center + t_vec2(radius, radius) * 0.9f), colors.marker);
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
                drawlist->AddRectFilled(t_vec2(left, pos.y + top), t_vec2(left + width, pos.y + box.y + box.height), look.quote_bar);
            }
            const t_rect rect(pos.x + box.x, pos.y + box.y, pos.x + box.x + box.width, pos.y + box.y + box.height);
            switch (block.kind) {
            case e_block::rule:
                drawlist->AddRectFilled(rect.Min, rect.Max, colors.line);
                break;
            case e_block::code: {
                const float rounding = (float)style::general::rounding;
                drawlist->AddRectFilled(rect.Min, rect.Max, look.block_fill, rounding);
                drawlist->AddRect(rect.Min, rect.Max, look.block_border, rounding, 0, pixels(1.f));
                if (const std::string_view language = document.language(block); box.header > 0.f) {
                    t_typeface* const font = style::themes::active.fonts.small_text.get();
                    const float edge = IM_ROUND(look.block_padding * scale), height = resources::fonts::line_height(font);
                    drawlist->AddText(font, height, rect.Min + t_vec2(edge, IM_TRUNC((edge + box.header - height) * 0.5f)), look.language, language.data(), language.data() + language.size());
                }
                lines(box.lines, box.lines_end, quoted, block.kind);
                break;
            }
            case e_block::table: {
                const int columns = block.columns_end - block.columns;
                for (int row = 0; row < block.rows; row++) {
                    const t_row& at = all.rows[box.rows + row];
                    if (pos.y + at.y >= clip.Max.y || pos.y + at.y + at.height <= clip.Min.y)
                        continue;
                    for (int column = 0; column < columns; column++) {
                        const t_column& in = all.columns[box.columns + row * columns + column];
                        lines(in.lines, in.lines_end, quoted, block.kind);
                    }
                    const float y = pos.y + at.y + at.height, thickness = pixels(row == 0 ? 2.f : 1.f);
                    if (row + 1 < block.rows || block.rows == 1)
                        drawlist->AddRectFilled(t_vec2(rect.Min.x, y - thickness), t_vec2(rect.Max.x, y), colors.line);
                }
                break;
            }
            default: lines(box.lines, box.lines_end, quoted, block.kind); break;
            }
        }
    };

    void draw_copy(t_drawlist* drawlist, const t_rect& rect, bool hovered, bool held, bool copied, float shows) {
        const style::t_look::t_icon_button& look = style::themes::active.icon_button;
        const style::scoped faded(style::opacity, style::opacity * shows);
        const float scale = style::scale, size = IM_ROUND(rect.GetWidth() * 0.5f), thickness = ImMax(1.f, 1.2f * scale), rounding = 2.f * scale;
        const t_vec2 at = ImTrunc(rect.GetCenter() - t_vec2(size, size) * 0.5f);
        drawlist->AddRectFilled(rect.Min, rect.Max, style::themes::active.markdown.block_fill, (float)style::general::rounding); // it can be over the code
        drawlist->AddRectFilled(rect.Min, rect.Max, look.fill.get(hovered, held), (float)style::general::rounding);
        const t_rgba color = copied ? style::t_tone(style::tones::accent) : look.icon.get(hovered, held);
        if (copied) {
            const t_vec2 points[] = { at + t_vec2(size * 0.05f, size * 0.55f), at + t_vec2(size * 0.36f, size * 0.86f), at + t_vec2(size * 0.95f, size * 0.18f) };
            drawlist->AddPolyline(points, 3, color, 0, thickness * 1.3f);
            return;
        }
        const float side = IM_ROUND(size * 0.7f);
        drawlist->AddRect(at + t_vec2(size - side, 0.f), at + t_vec2(size, side), color, rounding, 0, thickness);
        const t_rect front(at + t_vec2(0.f, size - side), at + t_vec2(side, size));
        drawlist->AddRectFilled(front.Min, front.Max, style::themes::active.markdown.block_fill, rounding);
        drawlist->AddRectFilled(front.Min, front.Max, look.fill.get(hovered, held), rounding);
        drawlist->AddRect(front.Min, front.Max, color, rounding, 0, thickness);
    }
}

std::string celosia::widgets::selected_text() {
    const auto view = views.find(selection.view);
    return view == views.end() || selection.from() == selection.to() ? std::string() : copy(view->second.document, selection.from(), selection.to());
}

std::string_view celosia::widgets::markdown(const char* label, std::string_view text, const t_markdown_options& options) {
    const t_id id = core::id(label);
    forget();
    t_view& view = views[id];
    view.last_used = ui::time;
    const t_document& document = view.document;
    const int changed = view.document.read(text, options.growing), blocks = (int)document.blocks.size();
    view.shown.changed(changed);
    view.measured.changed(changed);
    if (selection.view == id && changed < blocks && selection.to() > document.blocks[changed].begin && (selection.to() > (int)document.text.size() || selection.hash(document) != selection.says))
        selection.cursor = selection.anchor = 0;
    t_layout& all = core::measuring() ? view.measured : view.shown;
    const float width = IM_TRUNC(ImMax(core::room().x, core::font_size() * 4.f));
    all.update(document, width, core::mirrored());
    const t_vec2 pos = ImTrunc(core::cursor()), size(width, all.height());
    core::layout(t_vec2(core::measuring() ? all.used() : width, size.y), 0.f);
    if (core::measuring())
        return {};

    std::string_view clicked;
    const core::from_left as_it_reads(pos.x, pos.x + width); // what's in it is on the right where it begins there
    t_drawlist* const drawlist = core::drawlist();
    const t_rect rect(pos, pos + size), clip(drawlist->GetClipRectMin(), drawlist->GetClipRectMax());
    const bool visible = rect.Overlaps(clip);
    const int first = visible ? all.block_at(clip.Min.y - pos.y) : blocks, last = visible ? ImMin(all.block_at(clip.Max.y - pos.y) + 1, blocks) : blocks;
    const auto on_screen = [&](t_rect at) {
        at.Translate(pos);
        return at;
    };

    // links and buttons first, the text under them comes last. a few of those that don't show are there for the keyboard to go to
    core::push_id(label);
    accessibility::begin(id, accessibility::e_role::group, label);
    int hovered_stop = -1, held_stop = -1, pressed_stop = -1, focused_stop = -1, keyboard = -1;
    static std::string said;
    const auto use = [&](int n) {
        const t_stop& stop = all.stops[n];
        core::push_id(n);
        for (int k = stop.rects; k < stop.rects_end; k++) { // it can go on in another line
            const t_rect at = on_screen(all.rects[k]);
            const t_id item = core::id(k - stop.rects);
            const bool begins = k == stop.rects;
            const int flags = begins ? core::item_none : core::item_no_focus, before = core::item_count();
            const bool shows = core::add(at, item, flags);
            if (begins && accessibility::active) {
                accessibility::item(stop.link < 0 ? accessibility::e_role::button : accessibility::e_role::link, stop.link < 0 ? accessibility::words.copy : "");
                if (stop.link >= 0) {
                    const auto [from, to] = text_of(document, stop);
                    said.clear();
                    say(document, from, to, false, &said);
                    accessibility::name(said.empty() ? document.details.c_str() + document.links[stop.link].address : said.c_str());
                }
            }
            if (core::keyboard_in(before))
                keyboard = n;
            if (core::focused(item))
                focused_stop = n;
            bool hovered = false, held = false;
            if (shows && core::button(at, item, &hovered, &held, flags))
                pressed_stop = n;
            hovered_stop = hovered ? n : hovered_stop;
            held_stop = held ? n : held_stop;
            if (stop.link < 0)
                tooltip(accessibility::words.copy);
            else if (hovered || held || core::focused(item) || accessibility::active) { // where it goes, when it doesn't say so itself
                const auto [from, to] = text_of(document, stop);
                const std::string_view address = document.address(stop.link), title = document.title(stop.link);
                said = title;
                if (address != std::string_view(document.text).substr(from, to - from)) {
                    said += said.empty() ? "" : "\n";
                    said += address;
                }
                if (!said.empty())
                    tooltip(said.c_str());
            }
        }
        core::pop_id();
    };
    const auto describe = [&](int b) { // what's in a block, and its links
        const t_block& block = document.blocks[b];
        const t_box& box = all.boxes[b];
        int stop = box.stops;
        if (accessibility::active && block.kind == e_block::table) {
            const int columns = block.columns_end - block.columns;
            core::push_id(-1 - b);
            accessibility::begin(core::id("##table"), accessibility::e_role::list, accessibility::words.table, { .count = block.rows });
            for (int row = 0; row < block.rows; row++) {
                const t_row& at = all.rows[box.rows + row];
                accessibility::begin(core::id(row), accessibility::e_role::row, nullptr, { .position = row + 1, .count = block.rows });
                for (int column = 0; column < columns; column++) {
                    const t_column& in = all.columns[box.columns + row * columns + column];
                    const t_cell& cell = document.cells[block.cells + row * columns + column];
                    core::add(on_screen(t_rect(in.x, at.y, in.x + in.width, at.y + at.height)), 0);
                    accessibility::item(accessibility::e_role::text, "");
                    said.clear();
                    say(document, cell.begin, cell.end, false, &said);
                    accessibility::name(said.c_str());
                }
                accessibility::end();
                for (; stop < box.stops_end && all.rects[all.stops[stop].rects].Min.y < at.y + at.height; stop++)
                    use(stop);
            }
            accessibility::end();
            core::pop_id();
        }
        else if (accessibility::active && block.kind != e_block::rule) {
            using accessibility::e_role;
            said.clear();
            const t_place* task = nullptr;
            for (int p = box.places; p <= block.place; p++) {
                if (document.places[p].task != t_place::no_task)
                    task = &document.places[p];
                else
                    said += marker_of(document.places[p], false);
            }
            say(document, block.begin, block.end, block.kind == e_block::code || block.kind == e_block::html, &said);
            const unsigned int state = (task ? accessibility::state_disabled : 0) | (task && task->task == t_place::done ? accessibility::state_on : 0);
            core::add(on_screen(t_rect(box.x, box.y, box.x + box.width, box.y + box.height)), 0);
            accessibility::item(block.kind == e_block::heading ? e_role::heading : task ? e_role::checkbox : e_role::text, "", { .state = state, .position = block.kind == e_block::heading ? block.level : 0 });
            accessibility::name(said.c_str());
        }
        for (; stop < box.stops_end; stop++)
            use(stop);
    };
    const int stops = (int)all.stops.size();
    // the ones before and after what shows, a screen reader reads on there and the keyboard goes there
    const int from = visible ? ImMax(first - 1, 0) : blocks, to = visible ? ImMin(last + 1, blocks) : blocks;
    const int first_stop = from < blocks ? all.boxes[from].stops : stops, last_stop = from < to ? all.boxes[to - 1].stops_end : stops, at = view.keyboard < 0 ? 0 : view.keyboard;
    int sent_to = 0; // where page down or the like sends the keyboard
    if (float y = 0.f; stops > 0 && core::keyboard_goes(core::surface()->id, &y))
        if (const int b = all.block_at(y - pos.y); b < blocks)
            sent_to = ImMin(all.boxes[b].stops, stops - 1);
    int hidden[] = { 0, first_stop - 1, last_stop, at - 1, at, at + 1, sent_to, sent_to - 1, stops - 1 };
    std::sort(std::begin(hidden), std::end(hidden));
    const auto use_hidden = [&](int begin, int end) {
        for (int k = 0; k < IM_ARRAYSIZE(hidden); k++)
            if (hidden[k] >= begin && hidden[k] < end && (k == 0 || hidden[k] != hidden[k - 1]))
                use(hidden[k]);
    };
    use_hidden(0, first_stop);
    for (int b = from; b < to; b++)
        describe(b);
    use_hidden(last_stop, stops);
    accessibility::end();
    view.keyboard = keyboard;
    if (pressed_stop >= 0) {
        const t_stop& stop = all.stops[pressed_stop];
        if (stop.link < 0) {
            const t_block& block = document.blocks[stop.block];
            platform::set_clipboard(document.text.substr(block.begin, block.end - block.begin));
            accessibility::announce(accessibility::words.copied);
            view.copied = stop.block;
            view.copied_at = ui::time;
        }
        else
            clicked = document.address(stop.link);
    }

    // the text itself, it's selected with the mouse
    const t_id text_id = core::id("##text");
    int code_under_mouse = -1;
    if (core::hoverable(rect, 0))
        for (int b = first; b < last; b++)
            if (const t_box& box = all.boxes[b]; document.blocks[b].kind == e_block::code && on_screen(t_rect(box.x, box.y, box.x + box.width, box.y + box.height)).Contains(input::mouse_pos()))
                code_under_mouse = b;
    bool hovered = false, held = false;
    if (core::add(rect, text_id, core::item_no_focus))
        core::button(rect, text_id, &hovered, &held, core::item_no_focus);
    if (hovered_stop >= 0 && !held)
        ui::cursor = ui::cursor_hand;
    else if (hovered || held)
        ui::cursor = ui::cursor_text;

    const auto place_at = [&](t_vec2 at, int* under) {
        *under = 0;
        if (blocks == 0 || at.y < 0.f)
            return 0;
        int b = all.block_at(at.y);
        if (b == blocks)
            return *under = document.blocks[blocks - 1].end;
        if (b > 0 && at.y - all.boxes[b - 1].y - all.boxes[b - 1].height < all.boxes[b].y - at.y)
            b--;
        const auto [from, to] = all.lines_at(document, b, at);
        if (from == to)
            return *under = document.blocks[b].begin;
        int n = from;
        while (n + 1 < to && all.lines[n + 1].y <= at.y)
            n++;
        return all.at(document, all.lines[n], at.x, under);
    };
    if (core::activated(text_id) || held) {
        const bool now = core::activated(text_id) && input::mouse_clicked(input::left);
        int under;
        const int at = place_at(input::mouse_pos() - pos, &under);
        const auto unit = [&](int i, int* from, int* to) { // the word or the paragraph it's in
            const auto ends = [&](char c) { return c == '\n' || c == '\t'; };
            if (selection.unit == 2) {
                std::tie(*from, *to) = accessibility::word_at(document.text, i);
                while (*to > *from && (document.text[*to - 1] == ' ' || ends(document.text[*to - 1])))
                    --*to;
                return;
            }
            for (*from = i; *from > 0 && !ends(document.text[*from - 1]); --*from);
            for (*to = i; *to < (int)document.text.size() && !ends(document.text[*to]); ++*to);
        };
        if (now) {
            core::edit(0); // nothing is typed into anymore, ctrl+c is for this
            const bool on = input::key_down(keys::shift) && selection.view == id;
            selection.view = id;
            selection.unit = ImMin(input::mouse_clicks(input::left), 3);
            if (selection.unit == 1) {
                selection.cursor = at;
                selection.anchor = on ? selection.anchor : at;
            }
            else {
                unit(under, &selection.unit_from, &selection.unit_to);
                selection.anchor = selection.unit_from;
                selection.cursor = selection.unit_to;
            }
        }
        else if (selection.view == id && selection.unit == 1)
            selection.cursor = at;
        else if (selection.view == id) { // on from the word that was clicked, whole words at a time
            int from, to;
            unit(under, &from, &to);
            const bool back = from < selection.unit_from;
            selection.cursor = back ? from : ImMax(to, selection.unit_to);
            selection.anchor = back ? selection.unit_to : selection.unit_from;
        }
        selection.says = selection.hash(document);
        core::t_surface* const s = core::surface();
        const float mouse = input::mouse_pos().y, over = mouse < clip.Min.y ? mouse - clip.Min.y : mouse > clip.Max.y ? mouse - clip.Max.y : 0.f;
        if (over != 0.f && s->scroll_max > 0.f) { // it goes on there, the faster the further away
            s->scroll_target = ImClamp(s->scroll_target + over * 10.f * ImMin(ui::delta_time, 0.1f), 0.f, s->scroll_max);
            ui::animate();
        }
    }
    else if (selection.view == id && input::mouse_clicked(input::left) && core::popup_count() == core::popup_level())
        selection.anchor = selection.cursor;
    if ((selection.view == id || focused_stop >= 0) && !core::typing() && input::focused() && input::key_down(keys::control) && !input::key_down(keys::alt) && core::popup_count() == core::popup_level()) {
        if (input::key_pressed('A', false) && blocks > 0) {
            selection = { .view = id, .cursor = document.blocks[blocks - 1].end };
            selection.says = selection.hash(document);
        }
        if (selection.view == id && selection.from() != selection.to() && (input::key_pressed('C', false) || input::key_pressed(keys::insert, false)))
            platform::set_clipboard(copy(document, selection.from(), selection.to()));
    }

    if (visible) {
        const bool selected = selection.view == id;
        t_drawer drawer{ document, all, drawlist, pos, clip, selected ? selection.from() : 0, selected ? selection.to() : 0, hovered_stop, held_stop };
        for (int b = first; b < last; b++) {
            drawer.block(b);
            if (document.blocks[b].kind != e_block::code)
                continue;
            const int stop = all.boxes[b].stops;
            const double since = ui::time - view.copied_at;
            const bool copied = view.copied == b && since < 1.5;
            const bool wanted = code_under_mouse == b || focused_stop == stop || held_stop == stop || copied;
            const float shows = animations::set(animations::key("copy", core::id(b)), wanted ? 1.f : 0.f, style::themes::active.color_speed);
            if (copied)
                ui::animate_in((float)(1.5 - since));
            if (shows > 0.01f)
                draw_copy(drawlist, on_screen(all.rects[all.stops[stop].rects]), hovered_stop == stop, held_stop == stop, copied, shows);
        }
    }
    core::pop_id();

    if (!clicked.empty() && clicked[0] == '#') { // a heading in here
        for (int b = 0; b < blocks; b++)
            if (const t_block& block = document.blocks[b]; block.kind == e_block::heading && slug(std::string_view(document.text).substr(block.begin, block.end - block.begin)) == clicked.substr(1)) {
                const t_box& box = all.boxes[b];
                core::show(core::surface()->id, t_rect(pos.x, pos.y + box.y, pos.x + width, pos.y + box.y + box.height));
                break;
            }
    }
    else if (!clicked.empty() && options.opens_links)
        platform::open_link(clicked);
    return clicked;
}

static const celosia::ui::t_kept kept(views, checked, selection);
