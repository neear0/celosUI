#include "markdown.h"
#include <algorithm>
#include <cstring>
#include <numeric>
#include <utility>

// the blocks, line by line. what's still open after a line are quotes and lists in each other and the one block in them that
// lines go to. the next line first shows which of those go on, then if something new begins, the rest of it is text. this is
// how the rules explain it, with their numbers for the kinds of html

using namespace celosia::markdown;
using t_open = t_document::t_open;
using t_line = t_document::t_line;
using t_leaf = t_document::t_leaf;

namespace {
    bool blank(char c) { return c == ' ' || c == '\t'; }
    bool digit(char c) { return c >= '0' && c <= '9'; }
    bool letter(char c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }

    std::string_view trimmed(std::string_view text) {
        while (!text.empty() && blank(text.front()))
            text.remove_prefix(1);
        while (!text.empty() && blank(text.back()))
            text.remove_suffix(1);
        return text;
    }

    bool starts_with(std::string_view text, std::string_view with) { // letters in either case
        return text.size() >= with.size() && std::equal(with.begin(), with.end(), text.begin(), [](char a, char b) { return a == b || (letter(a) && (a | 32) == (b | 32)); });
    }
    bool contains(std::string_view text, std::string_view what) {
        for (size_t i = 0; i + what.size() <= text.size(); i++)
            if (starts_with(text.substr(i), what))
                return true;
        return false;
    }

    template<class T> void each_cell(std::string_view row, const T& cell) { // of a table's row
        row = trimmed(row);
        if (!row.empty() && row.front() == '|')
            row.remove_prefix(1);
        while (!row.empty()) {
            size_t end = 0;
            while (end < row.size() && row[end] != '|')
                end += row[end] == '\\' && end + 1 < row.size() ? 2 : 1;
            end = std::min<size_t>(end, row.size());
            cell(trimmed(row.substr(0, end)));
            row.remove_prefix(std::min<size_t>(end + 1, row.size()));
            if (trimmed(row).empty()) // the one at the end is only closed there
                break;
        }
    }
    int count_cells(std::string_view row) {
        int cells = 0;
        each_cell(row, [&](std::string_view) { cells++; });
        return cells;
    }

    bool is_rule(std::string_view line) { // * * *
        int marks = 0;
        for (const char c : line) {
            if (!blank(c) && c != line[0])
                return false;
            marks += c == line[0];
        }
        return marks >= 3;
    }

    int html_kind(std::string_view line, bool in_text) { // 0 when it isn't any
        static constexpr std::string_view whole[] = { "script", "pre", "textarea", "style" };
        static constexpr std::string_view names[] = { "address", "article", "aside", "base", "basefont", "blockquote", "body", "caption", "center", "col", "colgroup", "dd", "details", "dialog", "dir", "div", "dl", "dt",
            "fieldset", "figcaption", "figure", "footer", "form", "frame", "frameset", "h1", "h2", "h3", "h4", "h5", "h6", "head", "header", "hr", "html", "iframe", "legend", "li", "link", "main", "menu", "menuitem", "nav",
            "noframes", "ol", "optgroup", "option", "p", "param", "search", "section", "summary", "table", "tbody", "td", "tfoot", "th", "thead", "title", "tr", "track", "ul" };
        if (starts_with(line, "<!--")) return 2;
        if (starts_with(line, "<?")) return 3;
        if (starts_with(line, "<![CDATA[")) return 5;
        if (line.size() > 2 && line[1] == '!' && letter(line[2])) return 4;
        const bool closes = line.size() > 1 && line[1] == '/';
        const std::string_view rest = line.substr(closes ? 2 : 1);
        size_t end = 0;
        while (end < rest.size() && (letter(rest[end]) || digit(rest[end]) || rest[end] == '-'))
            end++;
        const std::string_view name = rest.substr(0, end), after = rest.substr(end);
        if (name.empty() || !letter(name[0]))
            return 0;
        const auto is = [&](std::string_view other) { return name.size() == other.size() && starts_with(name, other); };
        const bool ends = after.empty() || blank(after[0]) || after[0] == '>';
        if (!closes && ends && std::any_of(std::begin(whole), std::end(whole), is))
            return 1;
        if ((ends || starts_with(after, "/>")) && std::any_of(std::begin(names), std::end(names), is))
            return 6;
        if (in_text) // any other doesn't end a paragraph, and is a whole tag alone on its line
            return 0;
        const int tag = tag_length(line);
        return tag > 0 && trimmed(line.substr(tag)).empty() ? 7 : 0;
    }
    bool html_ends(int kind, std::string_view line) {
        switch (kind) {
        case 1: return contains(line, "</script>") || contains(line, "</pre>") || contains(line, "</textarea>") || contains(line, "</style>");
        case 2: return line.find("-->") != line.npos;
        case 3: return line.find("?>") != line.npos;
        case 4: return line.find('>') != line.npos;
        case 5: return line.find("]]>") != line.npos;
        default: return false; // at an empty line
        }
    }

    constexpr size_t deepest = 100;  // lists, items and quotes in each other. nobody writes that many, but it can be made to be slow
    constexpr size_t most_columns = 100;

    struct t_lines { int begin, end; };
    struct t_scratch {
        std::vector<t_line> lines; // of the blocks from the first new one on
        std::vector<t_lines> of;   // which of them each one has
        std::string joined;
        t_document::t_point now, point;
    };

    struct t_reader {
        t_document& out;
        const std::string_view in;
        t_scratch& scratch;
        t_document::t_point& now;
        bool undecided = false; // the line being read isn't whole, more of it is coming

        // the line, and how far it was read
        int begin = 0, end = 0;
        int at = 0, column = 0;
        bool in_tab = false; // at is in the middle of one
        int next = 0, next_column = 0, indent = 0; // the next that isn't blank, and how many spaces it is until there
        bool empty = false;  // there's none

        char peek(int i) const { return i < end ? in[i] : 0; }
        std::string_view rest() const { return in.substr(next, end - next); }

        void look() {
            if (next < at) {
                next = at;
                next_column = column;
                for (; next < end && blank(in[next]); next++)
                    next_column += in[next] == '\t' ? 4 - next_column % 4 : 1;
                empty = next == end;
            }
            indent = next_column - column;
        }
        void to_next() {
            at = next;
            column = next_column;
            in_tab = false;
        }
        void skip(int columns) { // a tab goes on up to the next column that four go into, it can be in the middle of it after
            while (columns > 0 && at < end) {
                const int width = in[at] == '\t' ? 4 - column % 4 : 1, by = std::min<int>(columns, width);
                in_tab = by < width;
                at += !in_tab;
                column += by;
                columns -= by;
            }
        }

        void add_line() {
            t_line line = { at, end, 0 };
            if (in_tab) {
                line.begin++;
                line.spaces = 4 - column % 4;
            }
            now.lines.push_back(line);
        }

        int place() const { // the innermost one
            for (size_t i = now.open.size(); i-- > 0; )
                if (now.open[i].kind != t_open::list)
                    return now.open[i].place;
            return -1;
        }

        void add_block(e_block kind) { // of the leaf's lines
            t_block block;
            block.kind = kind;
            block.gap = now.leaf.gap;
            block.place = place();
            block.source = now.leaf.source;
            out.blocks.push_back(block);
            scratch.of.push_back({ (int)scratch.lines.size(), (int)(scratch.lines.size() + now.lines.size()) });
            scratch.lines.insert(scratch.lines.end(), now.lines.begin(), now.lines.end());
            now.lines.clear();
            now.leaf = t_leaf();
        }

        void start(t_leaf::e_kind kind) {
            if (!now.open.empty() && now.open.back().kind == t_open::list)
                now.open.pop_back(); // there are only items in one
            t_leaf leaf;
            leaf.kind = kind;
            leaf.gap = now.gap;
            leaf.source = begin;
            if (!now.open.empty() && now.open.back().kind == t_open::item)
                leaf.first = std::exchange(now.open.back().empty, false);
            now.leaf = leaf;
            now.gap = false;
        }

        void take_definitions() { // of links, the lines at the start of a paragraph can have some
            std::string& all = scratch.joined;
            all.clear();
            for (const t_line& line : now.lines) {
                all += in.substr(line.begin, line.end - line.begin);
                all += '\n';
            }
            size_t used = 0;
            t_document::t_definition definition;
            while (const int length = used < all.size() && all[used] == '[' ? read_definition(std::string_view(all).substr(used), &definition) : 0) {
                out.definitions.push_back(definition);
                used += length;
            }
            now.lines.erase(now.lines.begin(), now.lines.begin() + std::count(all.begin(), all.begin() + used, '\n'));
        }

        void take_task() { // [ ] or [x]
            const t_line& line = now.lines[0];
            if (line.end - line.begin < 4 || in[line.begin] != '[' || in[line.begin + 2] != ']' || !blank(in[line.begin + 3]))
                return;
            const char mark = in[line.begin + 1];
            if (mark != ' ' && mark != 'x' && mark != 'X')
                return;
            out.places[now.open.back().place].task = mark == ' ' ? t_place::to_do : t_place::done;
            now.lines[0].begin += 3;
            while (blank(peek_in(now.lines[0])))
                now.lines[0].begin++;
            if (now.lines.size() > 1 && now.lines[0].begin == now.lines[0].end)
                now.lines.erase(now.lines.begin());
        }
        char peek_in(const t_line& line) const { return line.begin < line.end ? in[line.begin] : 0; }

        bool close_text(e_block kind) { // false when there were only definitions in it
            if (peek_in(now.lines[0]) == '[')
                take_definitions();
            if (now.lines.empty()) {
                now.gap |= now.leaf.gap;
                if (now.leaf.first)
                    now.open.back().empty = true;
                now.leaf = t_leaf();
                return false;
            }
            if (now.leaf.first)
                take_task();
            t_line& last = now.lines.back();
            while (last.end > last.begin && blank(in[last.end - 1]))
                last.end--;
            add_block(kind);
            return true;
        }

        void close_leaf() {
            switch (now.leaf.kind) {
            case t_leaf::none: break;
            case t_leaf::text: close_text(e_block::paragraph); break;
            case t_leaf::fence: {
                const int from = now.leaf.info, to = now.leaf.info_end;
                add_block(e_block::code);
                out.blocks.back().language = from; // in the source, until all of it is written
                out.blocks.back().language_end = to;
                break;
            }
            case t_leaf::indented: {
                const auto is_empty = [&](const t_line& line) { return trimmed(in.substr(line.begin, line.end - line.begin)).empty(); };
                while (!now.lines.empty() && is_empty(now.lines.back())) {
                    now.lines.pop_back();
                    add_gap();
                }
                add_block(e_block::code);
                break;
            }
            case t_leaf::html: {
                const t_line& first = now.lines.front(), & last = now.lines.back();
                if (now.leaf.ends == 2 && trimmed(in.substr(first.begin, first.end - first.begin)).substr(0, 4) == "<!--" && trimmed(in.substr(last.begin, last.end - last.begin)).ends_with("-->")) { // nobody is meant to see a comment
                    now.lines.clear();
                    now.gap |= now.leaf.gap;
                    now.leaf = t_leaf();
                }
                else
                    add_block(e_block::html);
                break;
            }
            case t_leaf::table: {
                const int columns = now.leaf.columns;
                add_block(e_block::table);
                out.blocks.back().columns = columns;
                out.blocks.back().columns_end = (int)out.columns.size();
                break;
            }
            }
        }

        void close(size_t matched) { // what doesn't go on
            close_leaf();
            while (now.open.size() > matched) {
                if (now.open.back().kind == t_open::item && now.open.back().empty) { // it shows anyway
                    start(t_leaf::text);
                    add_block(e_block::paragraph);
                }
                if (now.open.back().kind == t_open::quote && now.open.back().place == now.gap_in)
                    now.gap = false;
                now.open.pop_back();
            }
        }
        void add_gap() { // in the innermost quote, what comes after that isn't separated by it
            if (std::exchange(now.gap, true))
                return;
            now.gap_in = -1;
            for (const t_open& open : now.open)
                if (open.kind == t_open::quote)
                    now.gap_in = open.place;
        }

        void open(t_open::e_kind kind, char marker, int content, int number) {
            t_place added;
            added.parent = place();
            added.quote = kind == t_open::quote;
            const int index = (int)out.places.size();
            if (kind == t_open::item) {
                if (now.open.empty() || now.open.back().kind != t_open::list || now.open.back().marker != marker) {
                    if (!now.open.empty() && now.open.back().kind == t_open::list)
                        now.open.pop_back();
                    if (!now.open.empty())
                        now.open.back().empty = false;
                    now.open.push_back({ t_open::list, marker, false, number - 1, index });
                }
                added.marker = marker;
                added.number = ++now.open.back().content; // only the first one's counts
                added.list = now.open.back().place;
            }
            else {
                if (!now.open.empty() && now.open.back().kind == t_open::list)
                    now.open.pop_back();
                if (!now.open.empty())
                    now.open.back().empty = false;
            }
            out.places.push_back(added);
            now.open.push_back({ kind, marker, kind == t_open::item, content, index });
        }

        bool item(size_t matched, bool in_text) {
            int i = next, number = 0;
            char marker = in[i];
            if (digit(marker)) {
                for (int n = 0; n < 9 && digit(peek(i)); n++)
                    number = number * 10 + (in[i++] - '0');
                marker = peek(i);
                if ((marker != '.' && marker != ')') || (in_text && number != 1)) // a paragraph can go on with "14. "
                    return false;
            }
            i++;
            if (i < end && !blank(in[i]))
                return false;
            if (in_text && trimmed(in.substr(i, end - i)).empty())
                return false;
            close(matched);
            const int before = indent, width = i - next;
            to_next();
            skip(width);
            const int from = at, from_column = column;
            do
                skip(1);
            while (column - from_column < 5 && blank(peek(at)));
            int spaces = column - from_column;
            if (spaces < 1 || spaces > 4 || at >= end) { // what's in it is code, or nothing yet
                at = from;
                column = from_column;
                in_tab = false;
                if (blank(peek(at)))
                    skip(1);
                spaces = 1;
            }
            open(t_open::item, marker, before + width + spaces, number);
            return true;
        }

        bool heading(size_t matched) {
            int level = 0;
            while (peek(next + level) == '#')
                level++;
            if (level > 6 || (next + level < end && !blank(in[next + level])))
                return false;
            close(matched);
            start(t_leaf::text);
            int from = next + level, to = end;
            while (from < to && blank(in[from]))
                from++;
            while (to > from && blank(in[to - 1]))
                to--;
            int marks = to; // ## like this ##
            while (marks > from && in[marks - 1] == '#')
                marks--;
            if (marks < to && (marks == from || blank(in[marks - 1])))
                for (to = marks; to > from && blank(in[to - 1]); )
                    to--;
            now.lines.push_back({ from, to, 0 });
            now.leaf.first = false;
            add_block(e_block::heading);
            out.blocks.back().level = (unsigned char)level;
            return true;
        }

        bool underline() { // of a heading, the paragraph is one then
            const std::string_view line = trimmed(rest());
            if (line.find_first_not_of(line[0]) != line.npos)
                return false;
            const char mark = line[0];
            now.leaf.first = false; // no task
            if (!close_text(e_block::heading))
                return false;
            out.blocks.back().level = mark == '=' ? 1 : 2;
            return true;
        }

        bool fence(size_t matched) {
            const char marker = in[next];
            int to = next;
            while (peek(to) == marker)
                to++;
            if (to - next < 3 || (marker == '`' && in.substr(to, end - to).find('`') != in.npos))
                return false;
            close(matched);
            start(t_leaf::fence);
            now.leaf.marker = marker;
            now.leaf.length = to - next;
            now.leaf.indent = indent;
            now.leaf.info = to;
            now.leaf.info_end = end;
            return true;
        }
        bool fence_ends() const {
            int to = next;
            while (peek(to) == now.leaf.marker)
                to++;
            return indent < 4 && to - next >= now.leaf.length && trimmed(in.substr(to, end - to)).empty();
        }

        bool table() { // when this is the line under its head
            const std::string_view line = trimmed(rest()), head = in.substr(now.lines.back().begin, now.lines.back().end - now.lines.back().begin);
            if (line.find_first_not_of("|-: \t") != line.npos || line.find('-') == line.npos || (line.find('|') == line.npos && (line.find(':') == line.npos || head.find('|') == head.npos))) // a line without any is the one under a heading
                return false;
            const size_t before = out.columns.size();
            bool valid = true;
            each_cell(line, [&](std::string_view cell) {
                const bool left = !cell.empty() && cell.front() == ':', right = cell.size() > 1 && cell.back() == ':';
                cell.remove_prefix(left);
                cell.remove_suffix(right);
                valid &= !cell.empty() && cell.find_first_not_of('-') == cell.npos;
                out.columns.push_back(left && right ? e_align::middle : left ? e_align::left : right ? e_align::right : e_align::none);
            });
            if (!valid || out.columns.size() - before > most_columns || (int)(out.columns.size() - before) != count_cells(head)) {
                out.columns.resize(before);
                return false;
            }
            head_of_table((int)before);
            return true;
        }
        void head_of_table(int columns) { // the paragraph's last line is it
            if (now.lines.size() > 1) {
                const t_line head = now.lines.back();
                now.lines.pop_back();
                close_text(e_block::paragraph);
                start(t_leaf::table);
                now.leaf.source = head.begin;
                now.lines.push_back(head);
            }
            now.leaf.kind = t_leaf::table;
            now.leaf.columns = columns;
        }

        void guess_table() { // a line that begins with | is going to be the head of one
            if (now.leaf.kind != t_leaf::text)
                return;
            const std::string_view head = trimmed(in.substr(now.lines.back().begin, now.lines.back().end - now.lines.back().begin));
            const int cells = head.size() > 1 && head[0] == '|' ? count_cells(head) : 0;
            if (cells == 0 || cells > (int)most_columns)
                return;
            const size_t before = out.columns.size();
            out.columns.resize(before + cells, e_align::none);
            head_of_table((int)before);
        }

        bool says_nothing(bool in_text) const { // yet
            const std::string_view line = trimmed(rest());
            if (line.empty())
                return false;
            const char c = line[0];
            const bool same = line.find_first_not_of(c) == line.npos;
            if (same && ((c == '`' || c == '~') ? line.size() < 3 : strchr("-=*_+#|[!<\\", c) != nullptr))
                return true;
            size_t digits = 0;
            while (digits < line.size() && digit(line[digits]))
                digits++;
            if (digits > 0 && digits < 10 && (digits == line.size() || (digits + 1 == line.size() && (line.back() == '.' || line.back() == ')'))))
                return true;
            if (is_rule(line))
                return true;
            return in_text && line.find_first_not_of("|-: \t") == line.npos && line.find('|') != line.npos; // the line under a table's head
        }

        void take(int from, int to) { // a line
            begin = at = from;
            end = to > from && in[to - 1] == '\r' ? to - 1 : to;
            column = 0;
            in_tab = false;
            next = -1;

            // which of the open ones go on
            size_t matched = 0;
            for (; matched < now.open.size(); matched++) {
                const t_open& open = now.open[matched];
                if (open.kind == t_open::list)
                    continue;
                look();
                if (open.kind == t_open::quote) {
                    if (indent > 3 || peek(next) != '>')
                        break;
                    to_next();
                    skip(1);
                    if (blank(peek(at)))
                        skip(1);
                }
                else if (empty) {
                    if (open.empty) // it can only begin with one empty line
                        break;
                    to_next();
                }
                else if (indent >= open.content)
                    skip(open.content);
                else
                    break;
            }
            look();
            bool in_text = false;
            if (matched == now.open.size())
                switch (now.leaf.kind) {
                case t_leaf::text: in_text = !empty; break;
                case t_leaf::fence:
                    if (fence_ends()) {
                        close_leaf();
                        return;
                    }
                    if (undecided && !empty && rest().find_first_not_of(now.leaf.marker) == rest().npos)
                        return;
                    for (int i = now.leaf.indent; i > 0 && blank(peek(at)); i--)
                        skip(1);
                    add_line();
                    return;
                case t_leaf::indented:
                    if (indent < 4 && !empty)
                        break;
                    indent >= 4 ? skip(4) : to_next();
                    add_line();
                    return;
                case t_leaf::html:
                    if (empty && now.leaf.ends > 5)
                        break;
                    add_line();
                    if (html_ends(now.leaf.ends, in.substr(at, end - at)))
                        close_leaf();
                    return;
                default: break;
                }

            if (undecided && says_nothing(in_text))
                return;

            // what begins
            bool begins = false; // an item, that can go on in the next line
            while (!empty) {
                if (indent > 3) {
                    if (now.leaf.kind == t_leaf::text)
                        break;
                    close(matched);
                    skip(4);
                    start(t_leaf::indented);
                    add_line();
                    return;
                }
                const char c = in[next];
                const bool deeper = now.open.size() < deepest;
                if (c == '>' && deeper) {
                    close(matched);
                    to_next();
                    skip(1);
                    if (blank(peek(at)))
                        skip(1);
                    open(t_open::quote, '>', 0, 0);
                }
                else {
                    if (c == '#' && heading(matched))
                        return;
                    if ((c == '`' || c == '~') && fence(matched))
                        return;
                    if (c == '<')
                        if (const int kind = html_kind(rest(), now.leaf.kind == t_leaf::text)) {
                            close(matched);
                            start(t_leaf::html);
                            now.leaf.ends = kind;
                            add_line();
                            if (html_ends(kind, rest()))
                                close_leaf();
                            return;
                        }
                    if (in_text && (c == '-' || c == ':' || c == '|') && table())
                        return;
                    if (in_text && (c == '-' || c == '=') && underline())
                        return;
                    if ((c == '-' || c == '*' || c == '_') && is_rule(rest())) {
                        close(matched);
                        start(t_leaf::text);
                        add_block(e_block::rule);
                        return;
                    }
                    if (!(c == '-' || c == '*' || c == '+' || digit(c)) || !deeper || !item(matched, in_text))
                        break;
                    begins = true;
                }
                in_text = false;
                matched = now.open.size();
                look();
            }

            if (!empty && (now.leaf.kind == t_leaf::text || (now.leaf.kind == t_leaf::table && matched == now.open.size()))) { // a paragraph's lines go on without the > of a quote too
                to_next();
                add_line();
                return;
            }
            close(matched);
            if (empty) {
                if (!begins)
                    add_gap();
                return;
            }
            start(t_leaf::text);
            to_next();
            add_line();
        }
    };

}

static std::string_view without_half(std::string_view text) { // of a character: the rest of its bytes is still to come
    for (size_t at = text.size(), bytes = 1; at > 0 && bytes < 4; bytes++) {
        const unsigned char c = (unsigned char)text[--at];
        if (c < 0x80 || c >= 0xC0)
            return bytes < (c < 0x80 ? 1u : c < 0xE0 ? 2u : c < 0xF0 ? 3u : 4u) ? text.substr(0, at) : text;
    }
    return text;
}

int t_document::read(std::string_view from, bool more) {
    if (more)
        from = without_half(from);
    bool goes_on = from.size() >= (size_t)last.at && memcmp(from.data(), source.data(), last.at) == 0;
    if (goes_on && more == growing && from.size() == source.size() && memcmp(from.data() + last.at, source.data() + last.at, source.size() - last.at) == 0)
        return (int)blocks.size();
    growing = more;
    const int same = goes_on ? last.at : 0;
    source.replace(same, source.npos, from.substr(same));
    const std::string_view in = source;

    static thread_local t_scratch scratch;
    static thread_local std::vector<t_definition> definitions_before;
    definitions_before.assign(definitions.begin() + last.definitions, definitions.end());
    t_point& now = scratch.now, & point = scratch.point; // the line that's read, and the last one that begins
    bool open_end = false; // the last block isn't finished
    const auto read_blocks = [&] {
        blocks.resize(last.blocks);
        places.resize(last.places);
        columns.resize(last.columns);
        definitions.resize(last.definitions);
        if (last.leaf.first) // whether it's a task is only known once all of it is
            places[last.open.back().place].task = t_place::no_task;
        scratch.lines.clear();
        scratch.of.clear();
        now = last;
        t_reader reader{ *this, in, scratch, now };
        int at = last.at;
        for (size_t newline; (newline = in.find('\n', at)) != in.npos; at = (int)newline + 1)
            reader.take(at, (int)newline);
        point = now;
        point.at = at;
        point.blocks = (int)blocks.size();
        point.places = (int)places.size();
        point.columns = (int)columns.size();
        point.definitions = (int)definitions.size();
        reader.undecided = growing;
        if (at < (int)in.size())
            reader.take(at, (int)in.size());
        if (growing)
            reader.guess_table();
        const bool open_leaf = now.leaf.kind != t_leaf::none;
        const size_t before = blocks.size();
        reader.close(0);
        open_end = growing && !blocks.empty() && (open_leaf ? blocks.size() > before : blocks.back().source == at && blocks.back().kind == e_block::heading);
    };
    static const t_point start; // copied from, what's in last keeps its memory
    if (!goes_on)
        last = start;
    read_blocks();
    if (last.blocks > 0 && !std::equal(definitions.begin() + last.definitions, definitions.end(), definitions_before.begin(), definitions_before.end())) { // what goes by their names can be anywhere
        last = start;
        read_blocks();
    }
    by_label.resize(definitions.size());
    std::iota(by_label.begin(), by_label.end(), 0);
    std::stable_sort(by_label.begin(), by_label.end(), [&](int a, int b) { return definitions[a].label < definitions[b].label; });

    // what they say
    text.resize(last.text);
    runs.resize(last.runs);
    cells.resize(last.cells);
    links.resize(last.links);
    details.resize(last.details);
    const int first = last.blocks, count = (int)blocks.size();
    const auto note = [&] {
        point.text = (int)text.size();
        point.runs = (int)runs.size();
        point.cells = (int)cells.size();
        point.links = (int)links.size();
        point.details = (int)details.size();
    };
    const auto line = [&](int i) { return in.substr(scratch.lines[i].begin, scratch.lines[i].end - scratch.lines[i].begin); };
    for (int i = first; i < count; i++) {
        if (i == point.blocks)
            note();
        t_block& block = blocks[i];
        const t_lines lines = scratch.of[i - first];
        const bool grows = open_end && i + 1 == count;
        block.begin = (int)text.size();
        switch (block.kind) {
        case e_block::paragraph: case e_block::heading: {
            block.runs = (int)runs.size();
            std::string_view all;
            if (lines.end - lines.begin == 1)
                all = line(lines.begin);
            else {
                scratch.joined.clear();
                for (int n = lines.begin; n < lines.end; n++) {
                    if (n > lines.begin)
                        scratch.joined += '\n';
                    scratch.joined += line(n);
                }
                all = scratch.joined;
            }
            read_text(*this, all, grows);
            block.runs_end = (int)runs.size();
            break;
        }
        case e_block::code: case e_block::html:
            for (int n = lines.begin; n < lines.end; n++) {
                if (n > lines.begin)
                    text += '\n';
                text.append(scratch.lines[n].spaces, ' ');
                text += line(n);
            }
            {
                const std::string_view info = trimmed(in.substr(block.language, block.language_end - block.language));
                block.language = (int)details.size();
                read_word(info, &details);
                block.language_end = (int)details.size();
            }
            break;
        case e_block::table: {
            const int across = block.columns_end - block.columns;
            block.cells = (int)cells.size();
            block.rows = lines.end - lines.begin;
            for (int n = lines.begin; n < lines.end; n++) {
                int cell = 0;
                const auto add = [&](std::string_view raw, bool grows) {
                    if (cell == across)
                        return;
                    text.append(n > lines.begin || cell > 0, cell > 0 ? '\t' : '\n');
                    t_cell added = { (int)text.size(), 0, (int)runs.size(), 0 };
                    if (raw.find("\\|") != raw.npos) { // it's no other cell, in code neither
                        scratch.joined.clear();
                        for (size_t k = 0; k < raw.size(); k++)
                            if (raw[k] != '\\' || k + 1 == raw.size() || raw[k + 1] != '|')
                                scratch.joined += raw[k];
                        raw = scratch.joined;
                    }
                    read_text(*this, raw, grows);
                    added.end = (int)text.size();
                    added.runs_end = (int)runs.size();
                    cells.push_back(added);
                    cell++;
                };
                each_cell(line(n), [&](std::string_view raw) { add(raw, grows && n + 1 == lines.end && raw.data() + raw.size() == in.data() + in.size()); });
                while (cell < across)
                    add({}, false);
            }
            break;
        }
        case e_block::rule: break;
        }
        block.end = (int)text.size();
        text += '\n';
    }
    if (point.blocks == count)
        note();
    std::swap(last, point);
    return first;
}
