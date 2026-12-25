#include "markdown.h"
#include <algorithm>
#include <array>
#include <cstring>

// what's in a paragraph: bold and the like, links, pictures and code. it's cut into pieces first, and whether a * begins
// something, ends something or is just a * is only known once the ones after it were seen. then the pieces go into the text one
// after the other

using namespace celosia::markdown;

namespace {
    constexpr auto kinds = [] {
        std::array<unsigned char, 256> all = {};
        for (int c = 33; c < 127; c++)
            all[c] = !(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z'); // a sign
        for (const char c : { '\\', '`', '*', '_', '~', '[', ']', '!', '<', '&', ':', '.', '@', '\n' })
            all[(unsigned char)c] |= 2; // something may begin or end there
        return all;
    }();
    bool is_sign(char c) { return kinds[(unsigned char)c] & 1; }
    bool may_begin(char c) { return kinds[(unsigned char)c] & 2; }
    bool blank(char c) { return c == ' ' || c == '\t'; }
    bool space(char c) { return blank(c) || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
    bool digit(char c) { return c >= '0' && c <= '9'; }
    bool letter(char c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }

    unsigned int character(std::string_view text, size_t i) { // utf-8
        const auto byte = [&](size_t n) { return i + n < text.size() ? (unsigned char)text[i + n] & 0x3Fu : 0u; };
        const unsigned int c = (unsigned char)text[i];
        return c < 0xC0 ? c : c < 0xE0 ? (c & 0x1F) << 6 | byte(1) : c < 0xF0 ? (c & 0xF) << 12 | byte(1) << 6 | byte(2) : (c & 7) << 18 | byte(1) << 12 | byte(2) << 6 | byte(3);
    }
    unsigned int character_before(std::string_view text, size_t i) { // a newline at the start
        if (i == 0)
            return '\n';
        do i--; while (i > 0 && ((unsigned char)text[i] & 0xC0) == 0x80);
        return character(text, i);
    }
    void encode(std::string& out, unsigned int c) {
        if (c == 0 || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000))
            c = 0xFFFD;
        if (c < 0x80)
            out += (char)c;
        else if (c < 0x800)
            out += { (char)(0xC0 | c >> 6), (char)(0x80 | (c & 0x3F)) };
        else if (c < 0x10000)
            out += { (char)(0xE0 | c >> 12), (char)(0x80 | (c >> 6 & 0x3F)), (char)(0x80 | (c & 0x3F)) };
        else
            out += { (char)(0xF0 | c >> 18), (char)(0x80 | (c >> 12 & 0x3F)), (char)(0x80 | (c >> 6 & 0x3F)), (char)(0x80 | (c & 0x3F)) };
    }

    bool within(unsigned int c, unsigned int first, unsigned int last) { return c >= first && c <= last; }
    bool is_space(unsigned int c) { return c == ' ' || within(c, 9, 13) || c == 0xA0 || c == 0x1680 || within(c, 0x2000, 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000; }
    bool chinese_or_japanese(unsigned int c) { return within(c, 0x2E80, 0x312F) || within(c, 0x3190, 0x9FFF) || within(c, 0xF900, 0xFAFF) || within(c, 0xFE30, 0xFE4F) || within(c, 0xFF01, 0xFF9F) || within(c, 0x20000, 0x3FFFD); }
    bool korean(unsigned int c) { return within(c, 0x1100, 0x11FF) || within(c, 0x3130, 0x318F) || within(c, 0xAC00, 0xD7AF); }
    bool is_punctuation(unsigned int c) { // or a symbol. those of chinese and japanese aren't, they're next to letters without a space
        if (c < 0x80)
            return is_sign((char)c);
        return (within(c, 0xA1, 0xBF) && c != 0xAA && c != 0xB2 && c != 0xB3 && c != 0xB5 && !within(c, 0xB9, 0xBA) && !within(c, 0xBC, 0xBE)) || c == 0xD7 || c == 0xF7 || within(c, 0x2010, 0x2027) || within(c, 0x2030, 0x205E)
            || within(c, 0x20A0, 0x20CF) || within(c, 0x2190, 0x245F) || within(c, 0x249C, 0x24E9) || within(c, 0x2500, 0x2775) || within(c, 0x2794, 0x2BFF) || within(c, 0x2E00, 0x2E7F) || within(c, 0x1F000, 0x1FAFF);
    }

    struct t_name { std::string_view name; unsigned int c; };
    constexpr t_name names[] = { // of characters, the ones that are used
        { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' }, { "nbsp", 0xA0 }, { "copy", 0xA9 }, { "reg", 0xAE }, { "trade", 0x2122 }, { "hellip", 0x2026 }, { "mdash", 0x2014 }, { "ndash", 0x2013 },
        { "lsquo", 0x2018 }, { "rsquo", 0x2019 }, { "sbquo", 0x201A }, { "ldquo", 0x201C }, { "rdquo", 0x201D }, { "bdquo", 0x201E }, { "laquo", 0xAB }, { "raquo", 0xBB }, { "bull", 0x2022 }, { "middot", 0xB7 }, { "sect", 0xA7 },
        { "para", 0xB6 }, { "deg", 0xB0 }, { "plusmn", 0xB1 }, { "times", 0xD7 }, { "divide", 0xF7 }, { "minus", 0x2212 }, { "ne", 0x2260 }, { "le", 0x2264 }, { "ge", 0x2265 }, { "asymp", 0x2248 }, { "infin", 0x221E },
        { "sum", 0x2211 }, { "radic", 0x221A }, { "micro", 0xB5 }, { "pi", 0x3C0 }, { "frac12", 0xBD }, { "frac14", 0xBC }, { "frac34", 0xBE }, { "sup1", 0xB9 }, { "sup2", 0xB2 }, { "sup3", 0xB3 }, { "larr", 0x2190 }, { "uarr", 0x2191 },
        { "rarr", 0x2192 }, { "darr", 0x2193 }, { "harr", 0x2194 }, { "rArr", 0x21D2 }, { "check", 0x2713 }, { "cross", 0x2717 }, { "euro", 0x20AC }, { "pound", 0xA3 }, { "yen", 0xA5 }, { "cent", 0xA2 }, { "iexcl", 0xA1 }, { "iquest", 0xBF },
        { "auml", 0xE4 }, { "ouml", 0xF6 }, { "uuml", 0xFC }, { "Auml", 0xC4 }, { "Ouml", 0xD6 }, { "Uuml", 0xDC }, { "szlig", 0xDF }, { "eacute", 0xE9 }, { "egrave", 0xE8 }, { "agrave", 0xE0 }, { "ccedil", 0xE7 }, { "ntilde", 0xF1 },
        { "ensp", 0x2002 }, { "emsp", 0x2003 }, { "thinsp", 0x2009 }, { "shy", 0xAD }, { "zwnj", 0x200C }, { "zwj", 0x200D },
    };
    int read_name(std::string_view text, unsigned int* c) { // &amp; or &#38; or &#x26;. how long it is, 0 when it isn't one
        size_t i = 1;
        if (i < text.size() && text[i] == '#') {
            const bool hex = ++i < text.size() && (text[i] | 32) == 'x';
            i += hex;
            const size_t from = i;
            unsigned int value = 0;
            for (; i < text.size() && i - from < 8; i++) {
                const int lower = text[i] | 32, figure = digit(text[i]) ? text[i] - '0' : hex && lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : -1;
                if (figure < 0)
                    break;
                value = value * (hex ? 16 : 10) + figure;
            }
            *c = value;
            return i > from && i - from <= (hex ? 6u : 7u) && i < text.size() && text[i] == ';' ? (int)i + 1 : 0;
        }
        while (i < text.size() && i < 10 && (letter(text[i]) || digit(text[i])))
            i++;
        if (i == text.size() || text[i] != ';')
            return 0;
        for (const t_name& known : names)
            if (known.name == text.substr(1, i - 1)) {
                *c = known.c;
                return (int)i + 1;
            }
        return 0;
    }

    void add_plain(std::string* to, std::string_view raw) { // an address or a title, without the \ before signs
        for (size_t i = 0; i < raw.size(); i++) {
            unsigned int c;
            if (raw[i] == '\\' && i + 1 < raw.size() && is_sign(raw[i + 1]))
                *to += raw[++i];
            else if (const int length = raw[i] == '&' ? read_name(raw.substr(i), &c) : 0) {
                encode(*to, c);
                i += length - 1;
            }
            else
                *to += raw[i];
        }
    }

    size_t after_spaces(std::string_view raw, size_t i) {
        while (i < raw.size() && space(raw[i]))
            i++;
        return i;
    }

    // the parts of a link in raw from i on: what it is, and where it ends, npos when it isn't there
    size_t address_at(std::string_view raw, size_t i, std::string_view* address) {
        const size_t from = i;
        if (i < raw.size() && raw[i] == '<') {
            for (i++; i < raw.size() && raw[i] != '>'; i++) {
                if (raw[i] == '\n' || raw[i] == '<')
                    return raw.npos;
                i += raw[i] == '\\' && i + 1 < raw.size() && is_sign(raw[i + 1]);
            }
            if (i >= raw.size())
                return raw.npos;
            *address = raw.substr(from + 1, i - from - 1);
            return i + 1;
        }
        int open = 0;
        for (; i < raw.size() && (unsigned char)raw[i] > 32 && raw[i] != 127; i++) {
            if (raw[i] == '\\' && i + 1 < raw.size() && is_sign(raw[i + 1]))
                i++;
            else if (raw[i] == '(' && ++open > 32)
                return raw.npos;
            else if (raw[i] == ')' && --open < 0)
                break;
        }
        *address = raw.substr(from, i - from);
        return open > 0 ? raw.npos : i;
    }
    size_t title_at(std::string_view raw, size_t i, std::string_view* title) {
        if (i >= raw.size() || (raw[i] != '"' && raw[i] != '\'' && raw[i] != '('))
            return raw.npos;
        const char ends = raw[i] == '(' ? ')' : raw[i];
        const size_t from = ++i;
        for (; i < raw.size() && raw[i] != ends; i++) {
            if (ends == ')' && raw[i] == '(')
                return raw.npos;
            i += raw[i] == '\\' && i + 1 < raw.size() && is_sign(raw[i + 1]);
        }
        if (i >= raw.size())
            return raw.npos;
        *title = raw.substr(from, i - from);
        return i + 1;
    }
    size_t label_at(std::string_view raw, size_t i, std::string_view* label) { // [this]
        if (i >= raw.size() || raw[i] != '[')
            return raw.npos;
        const size_t from = ++i;
        for (; i < raw.size() && raw[i] != ']'; i++) {
            if (raw[i] == '[' || i - from > 999)
                return raw.npos;
            i += raw[i] == '\\' && i + 1 < raw.size() && is_sign(raw[i + 1]);
        }
        if (i >= raw.size())
            return raw.npos;
        *label = raw.substr(from, i - from);
        return i + 1;
    }
    std::string same_label(std::string_view label) { // in lower case, with a space for each few
        std::string same;
        for (size_t i = 0; i < label.size(); i++) {
            if (space(label[i])) {
                if (!same.empty() && same.back() != ' ')
                    same += ' ';
                continue;
            }
            const unsigned int c = character(label, i);
            if (c < 0x80)
                same += c >= 'A' && c <= 'Z' ? (char)(c | 32) : (char)c;
            else {
                encode(same, (within(c, 0xC0, 0xDE) && c != 0xD7) || within(c, 0x391, 0x3A9) || within(c, 0x410, 0x42F) ? c + 32 : within(c, 0x400, 0x40F) ? c + 80 : c);
                while (i + 1 < label.size() && ((unsigned char)label[i + 1] & 0xC0) == 0x80)
                    i++;
            }
        }
        if (!same.empty() && same.back() == ' ')
            same.pop_back();
        return same;
    }

    struct t_piece {
        enum e_kind : unsigned char { raw, decoded, code, soft, hard, marks, link, link_end, picture, picture_end } kind;
        int begin = 0, end = 0;   // in the raw text, in decoded or, of code, what's between the `
        int to = -1;              // the link or picture
        signed char before[3] = {}, after[3] = {}; // how many bold, italic and struck ones begin (1) or end (-1) before and after it
    };
    struct t_mark { // some * _ or ~ that may begin or end something
        int piece, previous, next;
        int count, whole;         // how many are left of how many
        char c;
        bool opens, closes;
    };
    struct t_bracket {
        int piece, mark;          // the last one before it
        int at;
        bool picture, others = false; // there was another one after it
    };
    struct t_pieces {
        std::vector<t_piece> all;
        std::vector<t_mark> marks;
        std::vector<t_bracket> brackets;
        std::string decoded;
    };

    struct t_text {
        t_document& out;
        const std::string_view raw;
        const bool growing;
        t_pieces& pieces;
        int from = 0;       // what comes after the last piece
        int last_mark = -1;
        size_t in_link = 0; // that many of the brackets have a link in them, so they aren't one
        std::array<int, 33> ticks = {}; // where the last ones of each length are
        bool knows_ticks = false;
        size_t no_more[4] = { raw.npos, raw.npos, raw.npos, raw.npos }; // the ends of html tags aren't looked for twice

        void add(t_piece piece) { pieces.all.push_back(piece); }
        void add_raw(int end) {
            if (end > from)
                add({ t_piece::raw, from, end });
        }

        int code(int i) { // on from the end of what begins at i
            int to = i;
            while (to < (int)raw.size() && raw[to] == '`')
                to++;
            const int length = to - i;
            int end = -1, end_to = to;
            if (length < (int)ticks.size() && !(knows_ticks && ticks[length] <= to)) {
                for (int k = to; end < 0; ) {
                    const size_t next = raw.find('`', k);
                    if (next == raw.npos) {
                        knows_ticks = true;
                        break;
                    }
                    for (k = (int)next; k < (int)raw.size() && raw[k] == '`'; )
                        k++;
                    const int found = k - (int)next;
                    if (found < (int)ticks.size())
                        ticks[found] = (int)next;
                    if (found == length) {
                        end = (int)next;
                        end_to = k;
                    }
                }
            }
            if (end < 0) {
                if (!growing || to == (int)raw.size()) {
                    if (growing) { // the start of some, or the end
                        add_raw(i);
                        from = to;
                    }
                    return to;
                }
                end = end_to = (int)raw.size();
                while (end > to && raw[end - 1] == '`')
                    end--;
            }
            add_raw(i);
            add({ t_piece::code, to, end });
            return from = end_to;
        }

        int marks(int i) {
            const char c = raw[i];
            int to = i;
            while (to < (int)raw.size() && raw[to] == c)
                to++;
            if (c == '~' && to - i > 2)
                return to;
            const unsigned int before = character_before(raw, i), after = to < (int)raw.size() ? character(raw, to) : '\n';
            // next to chinese and japanese there are no spaces, the rules would take **「this」**の for text
            const auto east_asian = [](unsigned int c) { return chinese_or_japanese(c) || korean(c); };
            const bool space_before = is_space(before), space_after = is_space(after), sign_before = is_punctuation(before), sign_after = is_punctuation(after);
            const bool left = !space_after && (!sign_after || space_before || sign_before || east_asian(before));
            const bool right = !space_before && (!sign_before || space_after || sign_after || east_asian(after));
            const bool opens = c == '_' ? left && (!right || sign_before || (chinese_or_japanese(before) && !letter((char)after))) : left;
            const bool closes = c == '_' ? right && (!left || sign_after) : right;
            if (!opens && !closes && !(growing && to == (int)raw.size()))
                return to;
            add_raw(i);
            add({ t_piece::marks, i, to });
            if (opens || closes) {
                const int index = (int)pieces.marks.size();
                if (last_mark >= 0)
                    pieces.marks[last_mark].next = index;
                pieces.marks.push_back({ (int)pieces.all.size() - 1, last_mark, -1, to - i, to - i, c, opens, closes });
                last_mark = index;
            }
            else if (space_before) // more is coming after a space, it begins there
                pieces.all.back().begin = to;
            return from = to;
        }

        void remove(int index) {
            t_mark& mark = pieces.marks[index];
            if (mark.previous >= 0)
                pieces.marks[mark.previous].next = mark.next;
            if (mark.next >= 0)
                pieces.marks[mark.next].previous = mark.previous;
            else
                last_mark = mark.previous;
        }

        void style(const t_mark& opener, const t_mark& closer, int count) { // what's between them
            const int what = opener.c == '~' ? 2 : count == 2 ? 0 : 1;
            pieces.all[opener.piece].after[what]++;
            pieces.all[closer.piece].before[what]--;
            pieces.all[opener.piece].end -= count;
            pieces.all[closer.piece].begin += count;
        }

        void match(int bottom) { // the marks after that one, they're gone then
            std::vector<t_mark>& marks = pieces.marks;
            int first = last_mark;
            if (first == bottom)
                return;
            while (marks[first].previous != bottom)
                first = marks[first].previous;
            int lowest[3][2][3]; // there's nothing below it for one like that
            for (auto& by_char : lowest)
                for (auto& by_open : by_char)
                    for (int& at : by_open)
                        at = bottom;
            for (int i = first; i >= 0; ) {
                t_mark& closer = marks[i];
                if (!closer.closes) {
                    i = closer.next;
                    continue;
                }
                int& low = lowest[closer.c == '*' ? 0 : closer.c == '_' ? 1 : 2][closer.opens][closer.whole % 3];
                int found = closer.previous;
                for (; found != bottom && found != low; found = marks[found].previous) {
                    const t_mark& opener = marks[found];
                    if (opener.c != closer.c || !opener.opens)
                        continue;
                    if (!((closer.opens || opener.closes) && closer.whole % 3 != 0 && (opener.whole + closer.whole) % 3 == 0))
                        break;
                }
                if (found == bottom || found == low) {
                    low = closer.previous;
                    const int next = closer.next;
                    if (!closer.opens)
                        remove(i);
                    i = next;
                    continue;
                }
                t_mark& opener = marks[found];
                if (closer.c == '~' && opener.count != closer.count) { // ~ and ~~ don't go together, neither of them does anything then
                    const int next = closer.next;
                    opener.next = next;
                    next >= 0 ? marks[next].previous = found : last_mark = found;
                    remove(found);
                    i = next;
                    continue;
                }
                const int count = opener.count >= 2 && closer.count >= 2 ? 2 : 1;
                style(opener, closer, count);
                opener.next = i; // what's between them doesn't match anything
                closer.previous = found;
                opener.count -= count;
                closer.count -= count;
                if (opener.count == 0)
                    remove(found);
                if (closer.count == 0) {
                    const int next = closer.next;
                    remove(i);
                    i = next;
                }
            }
            if (growing && bottom < 0) { // what's still open goes on
                for (int i = last_mark; i >= 0; i = marks[i].previous) {
                    t_mark& mark = marks[i];
                    t_piece& piece = pieces.all[mark.piece];
                    const bool at_end = piece.end == (int)raw.size();
                    if (mark.opens || at_end) {
                        if (mark.opens && !at_end) {
                            if (mark.c == '~')
                                piece.after[2]++;
                            else {
                                piece.after[0] += mark.count > 1;
                                piece.after[1] += mark.count % 2;
                            }
                        }
                        piece.begin = piece.end;
                    }
                }
            }
            last_mark = bottom;
            if (bottom >= 0)
                marks[bottom].next = -1;
        }

        int add_link(std::string_view address, std::string_view title, std::string_view scheme = {}) {
            t_link link = { (int)out.details.size(), 0, 0 };
            out.details += scheme;
            scheme.empty() ? add_plain(&out.details, address) : (void)(out.details += address);
            link.title = (int)out.details.size();
            add_plain(&out.details, title);
            link.end = (int)out.details.size();
            out.links.push_back(link);
            return (int)out.links.size() - 1;
        }

        const t_document::t_definition* definition(std::string_view name) const {
            if (out.definitions.empty())
                return nullptr;
            const std::string label = same_label(name);
            const auto at = std::lower_bound(out.by_label.begin(), out.by_label.end(), label, [&](int i, const std::string& label) { return out.definitions[i].label < label; });
            return at != out.by_label.end() && out.definitions[*at].label == label && !label.empty() ? &out.definitions[*at] : nullptr;
        }

        int close_bracket(int i) { // at a ]
            std::vector<t_bracket>& brackets = pieces.brackets;
            if (brackets.empty())
                return i + 1;
            const t_bracket bracket = brackets.back();
            const bool valid = bracket.picture || brackets.size() > in_link;
            brackets.pop_back();
            in_link = std::min<size_t>(in_link, brackets.size());
            if (!valid)
                return i + 1;
            int link = -2; // it isn't one. -1: it's one that isn't finished
            size_t end = raw.npos;
            std::string_view address, title;
            if (i + 1 < (int)raw.size() && raw[i + 1] == '(') {
                size_t at = after_spaces(raw, i + 2);
                at = address_at(raw, at, &address);
                if (at != raw.npos) {
                    const size_t next = after_spaces(raw, at);
                    end = next > at ? title_at(raw, next, &title) : raw.npos;
                    end = after_spaces(raw, end == raw.npos ? next : end);
                    if (end >= raw.size() || raw[end] != ')')
                        end = raw.npos;
                }
                if (end != raw.npos) {
                    link = add_link(address, title);
                    end++;
                }
                else if (growing && raw.find('\n', i) == raw.npos && raw.find(')', i) == raw.npos) { // its address is being written
                    link = -1;
                    end = raw.size();
                }
            }
            else if (growing && i + 1 == (int)raw.size() && !definition(raw.substr(bracket.at + 1, i - bracket.at - 1))) {
                link = -1;
                end = raw.size();
            }
            if (link == -2) {
                std::string_view label;
                const size_t after = label_at(raw, i + 1, &label);
                const t_document::t_definition* found = nullptr;
                if (after != raw.npos && !label.empty())
                    found = definition(label);
                else if (!bracket.others)
                    found = definition(raw.substr(bracket.at + 1, i - bracket.at - 1));
                if (found) {
                    link = (int)out.links.size();
                    t_link added = { (int)out.details.size(), 0, 0 };
                    out.details += found->address;
                    added.title = (int)out.details.size();
                    out.details += found->title;
                    added.end = (int)out.details.size();
                    out.links.push_back(added);
                    end = after != raw.npos ? after : i + 1;
                }
            }
            if (link == -2)
                return i + 1;
            if (link == -1)
                link = add_link({}, {});
            add_raw(i);
            match(bracket.mark);
            pieces.all[bracket.piece].kind = bracket.picture ? t_piece::picture : t_piece::link;
            pieces.all[bracket.piece].to = link;
            add({ bracket.picture ? t_piece::picture_end : t_piece::link_end });
            if (!bracket.picture)
                in_link = brackets.size();
            return from = (int)end;
        }

        int angle(int i) { // <https://...>, <somebody@somewhere> or html
            size_t to = i + 1;
            while (to < raw.size() && raw[to] != '<' && raw[to] != '>' && (unsigned char)raw[to] > 32)
                to++;
            if (to < raw.size() && raw[to] == '>') {
                const std::string_view inside = raw.substr(i + 1, to - i - 1);
                size_t scheme = 0;
                while (scheme < inside.size() && (letter(inside[scheme]) || (scheme > 0 && (digit(inside[scheme]) || inside[scheme] == '+' || inside[scheme] == '.' || inside[scheme] == '-'))))
                    scheme++;
                const bool address = scheme > 1 && scheme < 33 && scheme < inside.size() && inside[scheme] == ':';
                if (address || (inside.find('\\') == inside.npos && mail_at(inside) == inside.size() && !inside.empty())) {
                    add_raw(i);
                    add_address(i + 1, (int)to, address ? "" : "mailto:");
                    return from = (int)to + 1;
                }
            }
            if (const int length = html(i)) {
                const std::string_view tag = raw.substr(i, length);
                const bool breaks = tag.size() > 3 && (tag[1] | 32) == 'b' && (tag[2] | 32) == 'r' && !letter(tag[3]) && !digit(tag[3]) && tag[3] != '-', comment = tag.starts_with("<!--");
                if (breaks || comment) {
                    add_raw(i);
                    if (breaks)
                        add({ t_piece::hard });
                    return from = i + length;
                }
                for (size_t newline; (newline = raw.substr(from, i + length - from).find('\n')) != raw.npos; from += (int)newline + 1) {
                    add_raw(from + (int)newline);
                    add({ t_piece::soft, from + (int)newline });
                }
                return i + length; // as it's written, nothing begins in it
            }
            return i + 1;
        }
        int html(int i) {
            static constexpr std::string_view ends[] = { "-->", "?>", "]]>", ">" };
            const std::string_view rest = raw.substr(i);
            const int kind = rest.starts_with("<!--") ? 0 : rest.starts_with("<?") ? 1 : rest.starts_with("<![CDATA[") ? 2 : rest.size() > 2 && rest[1] == '!' && letter(rest[2]) ? 3 : 4;
            if (kind == 4)
                return tag_length(rest);
            if (no_more[kind] != raw.npos && (size_t)i >= no_more[kind])
                return 0;
            if (kind == 0 && (rest.starts_with("<!-->") || rest.starts_with("<!--->")))
                return rest[4] == '>' ? 5 : 6;
            const size_t end = rest.find(ends[kind], kind == 0 ? 4 : 2);
            if (end == rest.npos) {
                no_more[kind] = i;
                return 0;
            }
            return (int)(end + ends[kind].size());
        }

        void add_address(int begin, int end, std::string_view scheme) { // shown as it is
            const int link = scheme.empty() ? add_link({}, {}) : add_link(raw.substr(begin, end - begin), {}, scheme);
            if (scheme.empty()) {
                out.details += raw.substr(begin, end - begin);
                out.links.back().title = out.links.back().end = (int)out.details.size();
            }
            t_piece piece = { t_piece::link };
            piece.to = link;
            add(piece);
            add({ t_piece::raw, begin, end });
            add({ t_piece::link_end });
        }

        static size_t mail_at(std::string_view text) { // how long the address is that it starts with, 0 when it doesn't
            size_t i = 0;
            while (i < text.size() && (letter(text[i]) || digit(text[i]) || (text[i] != '@' && text[i] != '(' && text[i] != ')' && text[i] != ',' && text[i] != ':' && text[i] != ';' && text[i] != '<' && text[i] != '>' && text[i] != '[' && text[i] != ']' && text[i] != '\\' && text[i] != '"' && is_sign(text[i]))))
                i++;
            if (i == 0 || i == text.size() || text[i] != '@')
                return 0;
            size_t end = ++i;
            for (size_t from = i; i < text.size(); i++) {
                if (letter(text[i]) || digit(text[i]))
                    end = i + 1;
                else if (text[i] == '.' && end == i && i > from)
                    from = i + 1;
                else if (text[i] != '-' || i == from)
                    break;
            }
            return end > 0 && text[end - 1] != '@' ? end : 0;
        }

        int bare_address(int i) { // a : . or @ of one, on from its end when it is
            int begin = i;
            std::string_view scheme;
            size_t end = raw.npos;
            if (raw[i] == '@') {
                while (begin > from && (letter(raw[begin - 1]) || digit(raw[begin - 1]) || raw[begin - 1] == '.' || raw[begin - 1] == '-' || raw[begin - 1] == '_' || raw[begin - 1] == '+'))
                    begin--;
                const size_t length = begin < i ? mail_at(raw.substr(begin)) : 0;
                if (length == 0 || raw.substr(i, begin + length - i).find('.') == raw.npos)
                    return i + 1;
                end = begin + length;
                if (end < raw.size() && (raw[end] == '-' || raw[end] == '_'))
                    return i + 1;
                scheme = "mailto:";
            }
            else {
                if (raw[i] == ':') {
                    if (raw.substr(i, 3) != "://")
                        return i + 1;
                    while (begin > from && letter(raw[begin - 1]))
                        begin--;
                    const std::string_view name = raw.substr(begin, i - begin);
                    const auto is = [&](std::string_view other) { return name.size() == other.size() && std::equal(name.begin(), name.end(), other.begin(), [](char a, char b) { return (a | 32) == b; }); };
                    if (!is("https") && !is("http") && !is("ftp"))
                        return i + 1;
                    end = i + 3;
                }
                else {
                    begin = i - 3;
                    if (begin < from || (raw[begin] | 32) != 'w' || (raw[begin + 1] | 32) != 'w' || (raw[begin + 2] | 32) != 'w')
                        return i + 1;
                    end = i + 1;
                    scheme = "http://";
                }
                const size_t host = end;
                while (end < raw.size() && (letter(raw[end]) || digit(raw[end]) || raw[end] == '-' || raw[end] == '_' || raw[end] == '.' || (unsigned char)raw[end] >= 0x80))
                    end++;
                if (end == host || raw[host] == '.' || (!scheme.empty() && raw.substr(host, end - host).find('.') == raw.npos && !growing))
                    return i + 1;
                while (end < raw.size() && (unsigned char)raw[end] > 32 && raw[end] != '<')
                    end++;
                const std::string_view all = raw.substr(begin, end - begin);
                long open = (long)(std::count(all.begin(), all.end(), '(') - std::count(all.begin(), all.end(), ')'));
                for (bool more = true; more && end > host; ) { // not what the sentence goes on with
                    const char last = raw[end - 1];
                    more = false;
                    if (last == ')')
                        more = open++ < 0;
                    else if (last == ';') {
                        size_t name = end - 1;
                        while (name > host && (letter(raw[name - 1]) || digit(raw[name - 1])))
                            name--;
                        if (name < end - 1 && name > host && raw[name - 1] == '&') {
                            end = name;
                            more = true;
                        }
                    }
                    else
                        more = last == '?' || last == '!' || last == '.' || last == ',' || last == ':' || last == '*' || last == '_' || last == '~' || last == '\'' || last == '"';
                    end -= more;
                }
            }
            if (begin > 0 && raw[begin - 1] != ' ' && raw[begin - 1] != '\n' && raw[begin - 1] != '\t' && raw[begin - 1] != '(' && raw[begin - 1] != '*' && raw[begin - 1] != '_' && raw[begin - 1] != '~' && raw[begin - 1] != '"' && raw[begin - 1] != '\'' && raw[begin - 1] != '|' && raw[begin - 1] != '['
                && raw[begin - 1] != ':' && (unsigned char)raw[begin - 1] < 0x80)
                return i + 1;
            add_raw(begin);
            add_address(begin, (int)end, scheme);
            return from = (int)end;
        }

        void read() {
            const int size = (int)raw.size();
            for (int i = 0; ; ) {
                while (i < size && !may_begin(raw[i]))
                    i++;
                if (i >= size)
                    break;
                const char c = raw[i], next = i + 1 < size ? raw[i + 1] : 0;
                switch (c) {
                case '\\':
                    if (next == '\n') {
                        add_raw(i);
                        add({ t_piece::hard });
                        i = from = (int)after_blanks(i + 2);
                    }
                    else if (is_sign(next)) {
                        add_raw(i);
                        from = i + 1;
                        i += 2;
                    }
                    else {
                        if (growing && i + 1 == size) {
                            add_raw(i);
                            from = size;
                        }
                        i++;
                    }
                    break;
                case '\n': {
                    int end = i;
                    while (end > from && raw[end - 1] == ' ')
                        end--;
                    add_raw(end);
                    add({ i - end > 1 ? t_piece::hard : t_piece::soft, i });
                    i = from = (int)after_blanks(i + 1);
                    break;
                }
                case '`': i = code(i); break;
                case '*': case '_': case '~': i = marks(i); break;
                case '!': case '[':
                    if (c == '!' && next != '[') {
                        i++;
                        break;
                    }
                    add_raw(i);
                    if (!pieces.brackets.empty())
                        pieces.brackets.back().others = true;
                    from = i + (c == '!' ? 2 : 1);
                    pieces.brackets.push_back({ (int)pieces.all.size(), last_mark, from - 1, c == '!' });
                    add({ t_piece::raw, i, from });
                    i = from;
                    break;
                case ']': i = close_bracket(i); break;
                case '<': i = angle(i); break;
                case '&': {
                    unsigned int character;
                    if (const int length = read_name(raw.substr(i), &character)) {
                        add_raw(i);
                        const int begin = (int)pieces.decoded.size();
                        encode(pieces.decoded, character);
                        add({ t_piece::decoded, begin, (int)pieces.decoded.size() });
                        i = from = i + length;
                    }
                    else
                        i++;
                    break;
                }
                case ':': case '.': case '@': i = bare_address(i); break;
                default: i++; break;
                }
            }
            add_raw(size);
            if (growing && !pieces.brackets.empty()) { // [the text of a link
                const t_bracket bracket = pieces.brackets.back();
                if ((bracket.picture || pieces.brackets.size() > in_link) && bracket.at + 1 < size && !space(raw[bracket.at + 1])) {
                    match(bracket.mark);
                    pieces.all[bracket.piece].kind = bracket.picture ? t_piece::picture : t_piece::link;
                    pieces.all[bracket.piece].to = add_link({}, {});
                    add({ bracket.picture ? t_piece::picture_end : t_piece::link_end });
                }
            }
            match(-1);
        }
        size_t after_blanks(size_t i) const {
            while (i < raw.size() && blank(raw[i]))
                i++;
            return i;
        }

        void write() {
            const size_t first_run = out.runs.size(), start = out.text.size();
            int depth[3] = {};
            int link = -1, links = 0, picture = -1; // links: in each other, that's an address in the text of a link
            size_t picture_run = 0, picture_text = 0;
            unsigned char picture_style = 0;
            const auto style_now = [&] { return (unsigned char)((depth[0] > 0 ? bold : 0) | (depth[1] > 0 ? italic : 0) | (depth[2] > 0 ? struck : 0)); };
            const auto say = [&](std::string_view what, unsigned char more = 0) {
                if (out.text.size() > start && out.text.back() == '\n') // spaces at the start of a line don't show
                    while (!what.empty() && what.front() == ' ')
                        what.remove_prefix(1);
                if (what.empty())
                    return;
                const unsigned char style = style_now() | more;
                const int begin = (int)out.text.size(), end = begin + (int)what.size();
                out.text += what;
                if (out.runs.size() > first_run && out.runs.back().style == style && out.runs.back().link == link && out.runs.back().picture == picture)
                    out.runs.back().end = end;
                else
                    out.runs.push_back({ begin, end, link, picture, style });
            };
            for (size_t n = 0; n < pieces.all.size(); n++) {
                const t_piece& piece = pieces.all[n];
                for (int k = 0; k < 3; k++)
                    depth[k] += piece.before[k];
                switch (piece.kind) {
                case t_piece::raw: case t_piece::marks: say(raw.substr(piece.begin, piece.end - piece.begin)); break;
                case t_piece::decoded: say(std::string_view(pieces.decoded).substr(piece.begin, piece.end - piece.begin)); break;
                case t_piece::code: {
                    std::string_view inside = raw.substr(piece.begin, piece.end - piece.begin);
                    const auto gap = [](char c) { return c == ' ' || c == '\n'; };
                    if (inside.size() > 1 && gap(inside.front()) && gap(inside.back()) && inside.find_first_not_of(" \n") != inside.npos)
                        inside = inside.substr(1, inside.size() - 2);
                    for (size_t newline; (newline = inside.find('\n')) != inside.npos; inside.remove_prefix(newline + 1)) {
                        say(inside.substr(0, newline), code_style);
                        say(" ", code_style);
                    }
                    say(inside, code_style);
                    break;
                }
                case t_piece::hard: say("\n"); break;
                case t_piece::soft: { // between two chinese characters there's no space
                    size_t next = piece.begin + 1;
                    while (next < raw.size() && (blank(raw[next]) || raw[next] == '*' || raw[next] == '_' || raw[next] == '~' || raw[next] == '['))
                        next++;
                    const std::string_view before = std::string_view(out.text).substr(start);
                    if (next >= raw.size() || !chinese_or_japanese(character(raw, next)) || !chinese_or_japanese(character_before(before, before.size())))
                        say(" ");
                    break;
                }
                case t_piece::link:
                    if (links++ == 0)
                        link = piece.to;
                    break;
                case t_piece::link_end:
                    if (--links == 0)
                        link = -1;
                    break;
                case t_piece::picture:
                    if (picture < 0) {
                        picture = piece.to;
                        picture_run = out.runs.size();
                        picture_text = out.text.size();
                        picture_style = style_now();
                    }
                    break;
                case t_piece::picture_end:
                    if (picture >= 0) { // all of what it says is one
                        if (out.text.size() == picture_text)
                            out.text += no_description;
                        out.runs.resize(std::min<size_t>(picture_run, out.runs.size()));
                        out.runs.push_back({ (int)picture_text, (int)out.text.size(), link, picture, picture_style });
                        picture = -1;
                    }
                    break;
                }
                for (int k = 0; k < 3; k++)
                    depth[k] += piece.after[k];
            }
        }
        static constexpr unsigned char code_style = e_style::code;
    };
}

void celosia::markdown::read_text(t_document& to, std::string_view raw, bool growing) {
    static thread_local t_pieces pieces;
    pieces.all.clear();
    pieces.marks.clear();
    pieces.brackets.clear();
    pieces.decoded.clear();
    t_text text{ to, raw, growing, pieces };
    text.read();
    text.write();
}

int celosia::markdown::read_definition(std::string_view raw, t_document::t_definition* definition) {
    std::string_view label, address, title;
    size_t at = label_at(raw, 0, &label);
    if (at >= raw.size() || raw[at] != ':')
        return 0;
    definition->label = same_label(label);
    const size_t from = after_spaces(raw, at + 1);
    at = address_at(raw, from, &address);
    if (definition->label.empty() || at == raw.npos || at == from)
        return 0;
    const auto line_ends = [&](size_t i) { // nothing else is on it, on to the next one
        while (i < raw.size() && blank(raw[i]))
            i++;
        return i == raw.size() ? i : raw[i] == '\n' ? i + 1 : raw.npos;
    };
    size_t end = line_ends(at);
    const size_t next = after_spaces(raw, at), after = next > at ? title_at(raw, next, &title) : raw.npos;
    if (const size_t with_title = after != raw.npos ? line_ends(after) : raw.npos; with_title != raw.npos)
        end = with_title;
    else
        title = {};
    if (end == raw.npos)
        return 0;
    definition->address.clear();
    definition->title.clear();
    add_plain(&definition->address, address);
    add_plain(&definition->title, title);
    return (int)end;
}

void celosia::markdown::read_word(std::string_view raw, std::string* to) {
    add_plain(to, raw.substr(0, std::min<size_t>(raw.find_first_of(" \t"), raw.size())));
}

int celosia::markdown::tag_length(std::string_view raw) {
    size_t i = 1;
    const bool closes = i < raw.size() && raw[i] == '/';
    i += closes;
    if (i >= raw.size() || !letter(raw[i]))
        return 0;
    while (i < raw.size() && (letter(raw[i]) || digit(raw[i]) || raw[i] == '-'))
        i++;
    for (bool more = !closes; more; ) { // attributes
        const size_t name = after_spaces(raw, i);
        if (name == i || name >= raw.size() || !(letter(raw[name]) || raw[name] == '_' || raw[name] == ':'))
            break;
        i = name;
        while (i < raw.size() && (letter(raw[i]) || digit(raw[i]) || raw[i] == '_' || raw[i] == ':' || raw[i] == '.' || raw[i] == '-'))
            i++;
        size_t value = after_spaces(raw, i);
        if (value >= raw.size() || raw[value] != '=')
            continue;
        value = after_spaces(raw, value + 1);
        if (value >= raw.size())
            return 0;
        if (raw[value] == '"' || raw[value] == '\'') {
            const size_t end = raw.find(raw[value], value + 1);
            if (end == raw.npos)
                return 0;
            i = end + 1;
            continue;
        }
        for (i = value; i < raw.size() && !space(raw[i]) && !strchr("\"'=<>`", raw[i]); )
            i++;
        if (i == value)
            return 0;
    }
    i = after_spaces(raw, i);
    if (!closes && i < raw.size() && raw[i] == '/')
        i++;
    return i < raw.size() && raw[i] == '>' ? (int)i + 1 : 0;
}
