#include "../ui.h"
#include "../markdown/view.h"
#include "../code/patch.h"
#include <algorithm>

// code(), diff() and patch(): the lines that show are put into a document (markdown/markdown.h), with a block for those that are new, for those
// that are gone and for those that didn't change, and markdown/view.cpp shows it like any other. so they're drawn, selected, copied
// and read out loud like code in a text. what was found out about the texts is kept, and when one gets longer it goes on where it was

using namespace celosia;

namespace {
    constexpr int most_lines = 100; // in a block, only the last one is laid out again when there are more of them
    constexpr int no_number = INT_MIN;

    struct t_lines { // lines that become a block
        signed char sign; // 1: they were put in, -1: taken out, their numbers are the first text's then and otherwise the second one's. see t_about
        bool hidden;
        int from, to;
        int first;        // the number of that text's first line, no_number when they have none
        bool rest = false; // hidden because there are more than should show, to is how many
        bool operator==(const t_lines&) const = default;
    };

    size_t same_start(std::string_view a, std::string_view b) {
        if (b.starts_with(a))
            return a.size();
        return std::mismatch(a.begin(), a.end(), b.begin(), b.end()).first - a.begin();
    }

    float pixels(float size) { return larger(1.f, rounded(size * style::scale)); }
}

struct celosia::markdown::t_sources { // the texts it shows, as they were in the last frame
    struct t_text {
        std::string given;
        std::string clean;               // with \n for windows' \r\n
        bool cleaned = false;            // only when it has some of those
        size_t same = 0;                 // how much of it at its start is what it was the last time
        std::vector<code::t_part> parts; // its colors
        std::vector<code::t_span> marks; // words in it that changed
        t_words_of_code words;

        std::string_view text() const { return cleaned ? clean : given; }
        bool take(std::string_view now) { // false when it's still the same
            if (now == given) {
                same = text().size();
                return false;
            }
            if (now.find('\r') == now.npos) {
                same = same_start(text(), now);
                cleaned = false;
            }
            else {
                static std::string out;
                out.clear();
                for (size_t at = 0, end; at < now.size(); at = end) {
                    end = smaller(now.find('\r', at), now.size());
                    out += now.substr(at, end - at);
                    if (end < now.size()) { // one alone ends a line too
                        out += '\n';
                        end += now.substr(end).starts_with("\r\n") ? 2 : 1;
                    }
                }
                same = same_start(text(), out);
                clean.swap(out);
                cleaned = true;
            }
            const size_t first = now.starts_with(given) ? given.size() : 0;
            given.resize(first);
            given += now.substr(first);
            return true;
        }
    } before, after;
    code::t_compared compared; // for code() only where its lines begin
    std::vector<t_lines> rows, made; // what the document should be, and what it is
    struct t_marked { code::t_change change; size_t removed, added; }; // the first marks of each change
    std::vector<t_marked> marked;
    std::vector<code::t_span> opened; // lines of the first text that a click showed
    int language = -1, around = 0, first = 1, most = 0, wrong = 0; // wrong: the number of a line, see t_code_options::marked
    bool growing = false, whole = false; // whole: a click showed the rest
    std::vector<code::t_patched> files; // for patch(), whose text is in after. each of them has a view of its own
    int file_count = 0;

    void add(signed char sign, int from, int to, int first) {
        for (; from < to; from += most_lines)
            rows.push_back({ sign, false, from, smaller(from + most_lines, to), first });
    }

    void add_changes() { // all there is of a diff
        rows.clear();
        const std::vector<code::t_change>& changes = compared.changes;
        for (size_t i = 0; i <= changes.size(); i++) {
            add_same(i > 0 ? &changes[i - 1] : nullptr, i < changes.size() ? &changes[i] : nullptr);
            if (i < changes.size()) {
                add(-1, changes[i].before, changes[i].before_end, 1);
                add(1, changes[i].after, changes[i].after_end, 1);
            }
        }
    }

    void add_parts(const std::vector<code::t_patched::t_from>& parts) { // all there is of a file in a patch
        rows.clear();
        size_t next = 0; // change
        int last = 1;    // the number of the line after the part before
        for (size_t i = 0; i < parts.size(); i++) {
            const code::t_patched::t_from& part = parts[i];
            const int end = i + 1 < parts.size() ? parts[i + 1].after : compared.lines(true), end_before = i + 1 < parts.size() ? parts[i + 1].before : compared.lines(false);
            const int before = part.number_before > 0 ? part.number_before - part.before : no_number, after = part.number_after > 0 ? part.number_after - part.after : no_number;
            if (part.number_after > last) // these aren't in it
                rows.push_back({ 0, true, last, part.number_after, 0 });
            int at = part.after;
            for (; next < compared.changes.size() && compared.changes[next].before < end_before + (compared.changes[next].before_end == compared.changes[next].before) && compared.changes[next].after <= end; next++) {
                const code::t_change& change = compared.changes[next];
                if (change.before_end > end_before || change.after_end > end)
                    break;
                add(0, at, change.after, after);
                add(-1, change.before, change.before_end, before);
                add(1, change.after, change.after_end, after);
                at = change.after_end;
            }
            add(0, at, end, after);
            last = part.number_after > 0 ? part.number_after + end - part.after : last;
        }
    }

    void add_same(const code::t_change* last, const code::t_change* next) { // the lines between two changes
        const int from = last ? last->after_end : 0, to = next ? next->after : compared.lines(true), by = (last ? last->before_end : 0) - from; // by: from a line of the second text to the one in the first
        if (around < 0)
            return add(0, from, to, 1);
        int at = from, hidden = from + (last ? around : 0);
        const int until = to - (next ? around : 0);
        const auto hide = [&](int end) {
            if (end - hidden < 2) // the row for it would take as much room
                return;
            add(0, at, hidden, 1);
            rows.push_back({ 0, true, hidden, end, 1 });
            at = end;
        };
        for (const code::t_span& one : opened) {
            if (one.begin - by >= until)
                break;
            if (one.end - by <= hidden)
                continue;
            hide(one.begin - by);
            hidden = one.end - by;
        }
        hide(until);
        add(0, at, to, 1);
    }

    void cut(int max_lines) { // no more lines than that, and a row for the rest
        most = max_lines;
        if (most <= 0 || whole)
            return;
        int left = most; // lines there's still room for
        for (size_t i = 0; i < rows.size(); i++) {
            const int lines = rows[i].hidden ? 1 : rows[i].to - rows[i].from;
            if (lines <= left) {
                left -= lines;
                continue;
            }
            int rest = -left;
            for (size_t k = i; k < rows.size(); k++)
                rest += rows[k].hidden ? 0 : rows[k].to - rows[k].from;
            if (rest < 2) // the row for them would take as much room
                return;
            if (left > 0)
                rows[i].to = rows[i].from + left;
            rows.resize(left > 0 ? i + 1 : i);
            rows.push_back({ 0, true, 0, rest, 1, true });
            return;
        }
    }

    void find_marks() { // the changes from the first one on that's another one
        size_t same = 0;
        const auto stays = [&](const code::t_change& change) { return (size_t)compared.before[change.before_end] <= before.same && (size_t)compared.after[change.after_end] <= after.same; };
        while (same < marked.size() && same < compared.changes.size() && marked[same].change == compared.changes[same] && stays(compared.changes[same]))
            same++;
        if (same < marked.size()) {
            before.marks.resize(marked[same].removed);
            after.marks.resize(marked[same].added);
            marked.resize(same);
        }
        for (; same < compared.changes.size(); same++) {
            marked.push_back({ compared.changes[same], before.marks.size(), after.marks.size() });
            code::changed_words(before.text(), after.text(), compared, compared.changes[same], &before.marks, &after.marks);
        }
    }

    int fill(t_view& view) { // the document, from the first block on that isn't what it was. returns which one that is
        t_document& document = view.document;
        const auto begins = [&](const t_lines& row) -> const std::vector<int>& { return row.sign < 0 ? compared.before : compared.after; };
        const auto stays = [&](const t_lines& row) { return row.hidden || (size_t)begins(row)[row.to] <= (row.sign < 0 ? before : after).same; };
        size_t row = 0;
        while (row < rows.size() && row < made.size() && rows[row] == made[row] && stays(rows[row]))
            row++;
        const int block = (int)row;
        if (row < made.size())
            document.text.resize(document.blocks[row].begin);
        document.blocks.resize(row);
        view.about.resize(row);
        made.resize(row);
        for (; row < rows.size(); row++) {
            const t_lines& lines = rows[row];
            const t_text& of = lines.sign < 0 ? before : after;
            const int from = lines.hidden ? 0 : begins(lines)[lines.from], to = lines.hidden ? 0 : begins(lines)[lines.to];
            t_block& next = document.blocks.emplace_back();
            next.kind = lines.hidden ? e_block::fold : e_block::code;
            next.begin = (int)document.text.size();
            if (lines.hidden) {
                next.rows = lines.to - lines.from;
                next.level = lines.rest;
            }
            else
                document.text += of.text().substr(from, to - from - (to > from && of.text()[to - 1] == '\n'));
            next.end = (int)document.text.size();
            document.text += '\n';
            view.about.push_back({ &of.parts, lines.sign != 0 ? &of.marks : nullptr, lines.first != no_number ? &begins(lines) : nullptr, from, lines.first, lines.sign });
            made.push_back(lines);
        }
        return block;
    }

    void show_code(t_view& view, t_id id, int max_lines) {
        rows.clear();
        const int lines = compared.lines(true), line = wrong >= first && wrong - first < lines ? wrong - first : lines;
        add(0, 0, line, first);
        add(markdown::t_about::wrong, line, smaller(line + 1, lines), first);
        add(0, line + 1, lines, first);
        cut(max_lines);
        changed(view, id, fill(view));
    }
    void show_changes(t_view& view, t_id id, int max_lines) {
        add_changes();
        cut(max_lines);
        changed(view, id, fill(view));
    }
    void show_parts(t_view& view, t_id id, const std::vector<code::t_patched::t_from>& parts, int max_lines) {
        add_parts(parts);
        cut(max_lines);
        changed(view, id, fill(view));
    }
    void show_rest() { // from the next show_code() or the like on
        whole = true;
        before.same = before.text().size(), after.same = after.text().size();
        ui::redraw();
    }
};

using markdown::t_sources, markdown::t_view;

namespace {
    int language_of(const char* name, std::string_view title) { return name ? code::find(name) : title.empty() ? -1 : code::find(title); }

    int digits_of(int number) {
        int out = 1;
        for (; number >= 10; number /= 10)
            out++;
        return out;
    }

    void split(std::string_view text, size_t same, std::vector<int>* begins) { // where its lines begin, and how long it is. on from the last one that's the same
        while (!begins->empty() && (size_t)begins->back() >= same)
            begins->pop_back();
        size_t at = 0;
        if (begins->empty() && !text.empty())
            begins->push_back(0);
        if (!text.empty())
            for (at = begins->back(); (at = text.find('\n', at) + 1) != 0 && at < text.size(); )
                begins->push_back((int)at);
        begins->push_back((int)text.size());
    }

    // what it's called and how many lines changed, over them. until: where the button is
    void draw_header(const t_rect& rect, float until, std::string_view title, const char* added, const char* removed) {
        const style::t_look::t_diff& look = style::themes::active.diff;
        t_drawlist* const drawlist = core::drawlist();
        t_typeface* const font = style::themes::active.fonts.small_text.get();
        const float height = resources::fonts::line_height(font), gap = pixels(8.f);
        const auto width_of = [&](std::string_view text) { return render::text::size(text.data(), text.data() + text.size(), font).x; };
        t_vec2 at(rect.min.x + pixels(1.f) + pixels(style::themes::active.markdown.block_padding), rect.min.y + whole((rect.height() - height) * 0.5f));
        const auto put = [&](std::string_view text, t_rgba color) {
            if (text.empty())
                return;
            drawlist->text(at, color, text.data(), text.data() + text.size(), { font, height });
            at.x += width_of(text) + gap;
        };
        if (!added)
            return put(render::text::fitting(title, until - gap - at.x, font, true), style::themes::active.markdown.language);
        put(render::text::fitting(title, until - gap * 3.f - width_of(added) - width_of(removed) - at.x, font, true), look.name); // the name of a file is at the end of its path
        put(added, look.plus);
        put(removed, look.minus);
    }

    // the card it's all on, with that over it and a button that copies it in the corner, there while the mouse is on the card
    int show(t_view& view, t_id id, const char* label, std::string_view title, const code::t_compared* changes, std::string_view copies, const markdown::t_sheet& sheet) {
        const style::t_look::t_markdown& look = style::themes::active.markdown;
        const float line = pixels(1.f), size = pixels(24.f), width = whole(larger(core::room().x, core::font_size() * 4.f));
        const bool titled = !title.empty() || changes, filled = !view.document.blocks.empty() || !titled;
        const float header = titled ? larger(size + pixels(6.f), style::themes::active.fonts.small_text.get()->size + pixels(look.block_padding)) : 0.f;
        const float above = filled && !(titled && changes) ? pixels(4.f) : 0.f, below = filled ? pixels(4.f) : 0.f;
        markdown::t_layout& all = view.layout();
        all.update(view.document, width - line * 2.f, false, sheet);
        const t_vec2 pos = whole(core::cursor());
        const t_rect rect(pos, pos + t_vec2(width, line + header + above + all.height() + below + line));
        core::layout(t_vec2(core::measuring() ? all.used() + line * 2.f : width, rect.height()), 0.f);
        if (core::measuring())
            return -1;

        static std::string said;
        said = title;
        core::push_id(label);
        accessibility::begin(id, accessibility::e_role::group, said.c_str());
        accessibility::extent(rect);
        t_drawlist* const drawlist = core::drawlist();
        const bool visible = rect.overlaps(drawlist->clip());
        const float rounding = (float)style::general::rounding;
        if (visible) {
            drawlist->fill_rect(rect.min, rect.max, look.block_fill, rounding);
            drawlist->rect(rect.min, rect.max, look.block_border, rounding, line);
        }
        const t_rect over(pos, t_vec2(rect.max.x, pos.y + (titled ? header + line : above + all.face(0, markdown::e_style::code).size + below + line * 2.f)));
        const float down = whole((over.height() - size) * 0.5f), right = rect.max.x - smaller(down, pixels(look.block_padding));
        const t_rect corner(right - size, pos.y + down, right, pos.y + down + size);
        if (titled) {
            const bool shows = core::add(over, 0);
            char added[16] = "", removed[16] = "";
            if (changes && (shows || accessibility::active)) {
                snprintf(added, sizeof(added), "+%d", changes->changed(true));
                snprintf(removed, sizeof(removed), "\xE2\x88\x92%d", changes->changed(false)); // a minus
                accessibility::item(accessibility::e_role::text, "");
                accessibility::name(((said = added) += ' ', said += removed).c_str());
            }
            if (shows) {
                draw_header(over, corner.min.x, title, changes ? added : nullptr, removed);
                if (filled)
                    drawlist->fill_rect(t_vec2(pos.x + line, over.max.y - line), t_vec2(rect.max.x - line, over.max.y), look.line);
            }
        }

        const t_id copy = core::id("##copy"); // it's over the text, so it comes before it and is drawn after it
        const bool under_mouse = core::hoverable(rect, 0);
        bool hovered = false, held = false, pressed = false;
        const bool reached = core::add(corner, copy);
        accessibility::item(accessibility::e_role::button, accessibility::words.copy);
        if (reached)
            pressed = core::button(corner, copy, &hovered, &held);
        widgets::tooltip(accessibility::words.copy);
        const bool wanted = under_mouse || hovered || held || core::focused(copy);
        if (pressed) {
            platform::set_clipboard(std::string(copies));
            accessibility::announce(accessibility::words.copied);
            view.copied = 0;
            view.copied_at = ui::time;
        }
        const int stop = markdown::show(view, id, pos + t_vec2(line, line + header + above));
        const double since = ui::time - view.copied_at;
        const bool copied = view.copied >= 0 && since < 1.5;
        if (hovered)
            ui::cursor = ui::cursor_hand;
        if (copied)
            ui::animate_in((float)(1.5 - since));
        const float shows = animations::set(animations::key("copy", copy), wanted || copied ? 1.f : 0.f, style::themes::active.color_speed);
        if (visible && shows > 0.01f)
            markdown::draw_copy(drawlist, corner, hovered, held, copied, shows);
        accessibility::end();
        core::pop_id();
        markdown::menu(view, id);
        return stop;
    }

    t_sources& sources_of(t_view& view) {
        if (!view.sources)
            view.sources = std::make_shared<t_sources>();
        return *view.sources;
    }
}

void celosia::widgets::code(const char* label, std::string_view text, const t_code_options& options) {
    const t_id id = core::id(label);
    t_view& view = markdown::view(id, markdown::e_shows::code);
    t_sources& of = sources_of(view);
    const std::string_view name(label, render::text::label_end(label) - label);
    const int language = language_of(options.language, name);
    const int first = clamp(options.first, 0, 1000000000);
    const bool other = of.after.take(text), colored = language != of.language;
    of.language = language;
    if (other || colored)
        of.after.words.read(of.after.text(), of.after.same, language, 0, 0, &of.after.parts);
    if (other && of.after.same == 0) // another one
        of.whole = false;
    if (other || first != of.first || options.marked != of.wrong || options.max_lines != of.most || of.compared.after.empty()) {
        of.first = first;
        of.wrong = options.marked;
        split(of.after.text(), of.after.same, &of.compared.after);
        of.show_code(view, id, options.max_lines);
    }
    const std::string_view title = !name.empty() || !options.language ? name : options.language;
    if (show(view, id, label, title, nullptr, of.after.given, { .on = true, .digits = options.numbers ? larger(digits_of(of.first + of.compared.lines(true) - 1), 2) : 0 }) < 0)
        return;
    of.show_rest();
    of.show_code(view, id, options.max_lines);
}

void celosia::widgets::diff(const char* label, std::string_view before, std::string_view after, const t_diff_options& options) {
    const t_id id = core::id(label);
    t_view& view = markdown::view(id, markdown::e_shows::changes);
    t_sources& of = sources_of(view);
    const std::string_view name(label, render::text::label_end(label) - label);
    const int language = language_of(options.language, name);
    const bool other_before = of.before.take(before), other = of.after.take(after) || other_before || options.growing != of.growing || of.compared.after.empty();
    if (other || language != of.language) {
        of.language = language;
        for (t_sources::t_text* const text : { &of.before, &of.after })
            text->words.read(text->text(), text->same, language, 0, 0, &text->parts);
    }
    if (other) {
        of.growing = options.growing;
        code::compare(of.before.text(), of.after.text(), &of.compared, options.growing);
        of.find_marks();
        if (other_before)
            of.opened.clear(), of.whole = false;
    }
    const int around = clamp(options.around, -1, 1000000000);
    if (other || around != of.around || options.max_lines != of.most) {
        of.around = around;
        of.show_changes(view, id, options.max_lines);
    }
    const int digits = options.numbers ? larger(digits_of(larger(of.compared.lines(false), of.compared.lines(true))), 2) : 0;
    const int stop = show(view, id, label, name, &of.compared, of.after.given, { .on = true, .digits = digits, .signs = true });
    if (stop < 0)
        return;
    // the lines that were hidden there show from now on
    const t_lines row = of.rows[view.layout().stops[stop].block];
    if (!row.rest) {
        int by = 0;
        for (const code::t_change& change : of.compared.changes)
            if (change.after_end <= row.from)
                by = change.before_end - change.after_end;
        of.opened.push_back({ row.from + by, row.to + by });
        std::sort(of.opened.begin(), of.opened.end(), [](const code::t_span& a, const code::t_span& b) { return a.begin < b.begin; });
    }
    of.show_rest(); // also when it's others, somebody who looks for more isn't to be kept from it
    of.show_changes(view, id, options.max_lines);
}

void celosia::widgets::patch(const char* label, std::string_view patch, const t_patch_options& options) {
    t_sources& all = sources_of(markdown::view(core::id(label), markdown::e_shows::patch));
    const bool other = all.after.take(patch);
    if (other)
        all.file_count = code::read_patch(all.after.given, &all.files);
    core::push_id(label);
    for (int i = 0; i < all.file_count; i++) {
        const code::t_patched& file = all.files[i];
        core::push_id(i);
        const t_id id = core::id("##file");
        t_view& view = markdown::view(id, markdown::e_shows::changes);
        t_sources& of = sources_of(view);
        if (other || options.max_lines != of.most || of.compared.after.empty()) {
            const int language = code::find(file.name);
            const bool other_words = (int)of.before.take(file.before) + of.after.take(file.after) > 0 || language != of.language;
            of.language = language;
            of.compared = file.compared;
            if (other_words)
                for (const bool after : { false, true }) { // each part on its own, what's in between isn't there
                    t_sources::t_text& text = after ? of.after : of.before;
                    const std::vector<int>& begins = after ? of.compared.after : of.compared.before;
                    text.parts.clear();
                    for (size_t part = 0; part < file.parts.size() && language >= 0; part++) {
                        const int from = begins[after ? file.parts[part].after : file.parts[part].before];
                        const int to = part + 1 < file.parts.size() ? begins[after ? file.parts[part + 1].after : file.parts[part + 1].before] : begins.back();
                        code::read_all(text.text().substr(from, to - from), language, from, &text.parts);
                    }
                }
            if (other_words && of.after.same == 0)
                of.whole = false;
            of.find_marks();
            of.show_parts(view, id, file.parts, options.max_lines);
        }
        int most = 0;
        for (const code::t_patched::t_from& part : file.parts)
            most = larger(most, larger(part.number_before > 0 ? part.number_before - part.before + of.compared.lines(false) : 0, part.number_after > 0 ? part.number_after - part.after + of.compared.lines(true) : 0));
        static std::string title;
        title = file.name_before.empty() ? "" : file.name_before + " \xE2\x86\x92 "; // an arrow
        title += file.name;
        if (show(view, id, "##file", title, file.what == code::t_patched::binary ? nullptr : &of.compared, file.all, { .on = true, .digits = options.numbers && most > 0 ? larger(digits_of(most), 2) : 0, .signs = true, .opens = false }) >= 0) {
            of.show_rest();
            of.show_parts(view, id, file.parts, options.max_lines);
        }
        core::pop_id();
    }
    core::pop_id();
}
