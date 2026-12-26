#include "../ui.h"
#include "../resources/breaks.h"
#include "../resources/shaping.h"
#include <algorithm>
#include <charconv>
#include <utility>

// text_box(), text_area() and number(): the text is the app's std::string, what's kept here is where the cursor is, what can
// be undone and where the lines break. only the lines around what changed are worked out again, and only the ones that show are
// drawn. so a megabyte costs about as much as a short text, also while it's typed in

using namespace celosia;

namespace {
    // utf-8. an index into the text is always at the start of a character
    int decode(const char* at, const char* end, unsigned int* out) { // the length of the character at "at"
        const unsigned char first = (unsigned char)*at;
        const int length = first < 0x80 ? 1 : first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 0;
        if (length == 1) {
            *out = first;
            return 1;
        }
        *out = 0xFFFD;
        if (length == 0 || end - at < length)
            return 1;
        unsigned int character = first & (0xFF >> (length + 1));
        for (int i = 1; i < length; i++) {
            if (((unsigned char)at[i] & 0xC0) != 0x80)
                return 1;
            character = character << 6 | ((unsigned char)at[i] & 0x3F);
        }
        *out = character;
        return length;
    }

    unsigned int character_at(const std::string& text, int i) {
        unsigned int c = 0;
        if (i < (int)text.size())
            decode(text.data() + i, text.data() + text.size(), &c);
        return c;
    }

    int next_character(const std::string& text, int i) {
        unsigned int c;
        return i < (int)text.size() ? i + decode(text.data() + i, text.data() + text.size(), &c) : i;
    }

    int previous_character(const std::string& text, int i) {
        for (int back = smaller(i, 4); back > 1; back--)
            if (next_character(text, i - back) == i)
                return i - back; // the longest that ends here, its last byte alone looks like a stray one
        return larger(i - 1, 0);
    }

    bool mark(unsigned int c) { // hebrew and arabic vowels, and the signs of the scripts from hindi to burmese
        const auto in = [c](unsigned int first, unsigned int last) { return c >= first && c <= last; };
        if (c < 0x591 || c > 0x17D3 || c == 0xB83 || in(0xD54, 0xD56)) // the last ones are letters where others have signs
            return false;
        if (c < 0x900)
            return in(0x591, 0x5BD) || c == 0x5BF || in(0x5C1, 0x5C2) || in(0x5C4, 0x5C5) || c == 0x5C7 || in(0x610, 0x61A) || in(0x64B, 0x65F) || c == 0x670 || in(0x6D6, 0x6DC) || in(0x6DF, 0x6E4)
                || in(0x6E7, 0x6E8) || in(0x6EA, 0x6ED) || in(0x8D3, 0x8E1) || in(0x8E3, 0x8FF);
        if (c < 0xE00) { // they're laid out alike, but for sinhala
            const unsigned int at = c & 0x7F;
            return c >= 0xD80 ? in(0xD81, 0xD83) || in(0xDCA, 0xDDF) || in(0xDF2, 0xDF3) : at <= 3 || at == 0x3C || (at >= 0x3E && at <= 0x4D) || (at >= 0x51 && at <= 0x57) || at == 0x62 || at == 0x63 || in(0xA70, 0xA71) || c == 0x93A || c == 0x93B || c == 0x94E || c == 0x94F;
        }
        return c == 0xE31 || in(0xE33, 0xE3A) || in(0xE47, 0xE4E) || c == 0xEB1 || in(0xEB3, 0xEBC) || in(0xEC8, 0xECE) || in(0x102B, 0x103E) || in(0x1056, 0x1059) || in(0x17B4, 0x17D3);
    }
    bool joins_next(unsigned int c) { return c == 0x94D || c == 0x9CD || c == 0xACD || c == 0xB4D || c == 0xC4D || c == 0xD4D || c == 0x1039 || c == 0x17D2; } // the consonant after it is written with the one before

    bool joins(unsigned int c) { // drawn with the character before it: accents, emoji variations and skin tones
        return mark(c) || (c >= 0x300 && c <= 0x36F) || (c >= 0x1AB0 && c <= 0x1AFF) || (c >= 0x20D0 && c <= 0x20FF) || (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0xE0020 && c <= 0xE007F) || c == 0x200C || c == 0x200D;
    }
    bool flag_half(unsigned int c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }

    bool inside(const std::string& text, int i) { // in the middle of what's seen as one character, the cursor doesn't go there
        if (i <= 0 || i >= (int)text.size())
            return false;
        const unsigned int c = character_at(text, i);
        if (c < 0x300)
            return false;
        const unsigned int last = character_at(text, previous_character(text, i));
        if (joins(c) || last == 0x200D || (joins_next(last) && c >= 0x900 && c < 0x17B4))
            return true;
        if (!flag_half(c))
            return false;
        int before = 0; // flags are pairs
        for (int k = previous_character(text, i); flag_half(character_at(text, k)); k = previous_character(text, k)) {
            before++;
            if (k == 0)
                break;
        }
        return before % 2 == 1;
    }

    int right_of(const std::string& text, int i) {
        do i = next_character(text, i); while (inside(text, i));
        return i;
    }
    int left_of(const std::string& text, int i) {
        do i = previous_character(text, i); while (inside(text, i));
        return i;
    }
    int erased_from(const std::string& text, int i) { // where backspace goes: vowels and signs are typed one by one from hebrew to khmer, it takes them back like that
        const auto one_by_one = [](unsigned int c) { return c >= 0x590 && c < 0x1800; };
        const int last = previous_character(text, i);
        const unsigned int c = character_at(text, last);
        return one_by_one(c) || ((c == 0x200C || c == 0x200D) && one_by_one(character_at(text, previous_character(text, last)))) ? last : left_of(text, i);
    }

    enum e_kind { space, word, sign, unspaced }; // unspaced: a letter of a script without spaces between words
    e_kind kind_of(unsigned int c) {
        if (c <= 32 || c == 0xA0 || c == 0x3000)
            return space;
        if (c < 0x80)
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ? word : sign;
        if (resources::breaks::has_words(c))
            return unspaced;
        const auto in = [c](unsigned int first, unsigned int last) { return c >= first && c <= last; };
        return (in(0xA1, 0xBF) && c != 0xAA && c != 0xB5 && c != 0xBA) || in(0x2010, 0x206F) || in(0x3001, 0x3020) || c == 0x5BE || c == 0x5C0 || c == 0x5C3 || in(0x60C, 0x60D) || c == 0x61B
            || in(0x61E, 0x61F) || in(0x66A, 0x66D) || c == 0x6D4 || in(0x964, 0x965) || in(0x104A, 0x104F) || in(0x17D4, 0x17DA) ? sign : word;
    }

    struct t_span { int begin, end; };
    t_span word_at(const std::string& text, int i) { // the one the character at i is in, or the spaces or signs it's one of. never past a newline
        const e_kind kind = kind_of(character_at(text, i));
        const auto same = [&](int n) { return text[n] != '\n' && kind_of(character_at(text, n)) == kind; };
        t_span span = { i, i };
        while (span.begin > 0 && same(left_of(text, span.begin)))
            span.begin = left_of(text, span.begin);
        while (span.end < (int)text.size() && same(span.end))
            span.end = right_of(text, span.end);
        if (kind == unspaced) {
            static thread_local std::vector<unsigned char> starts; // screen readers ask on another one
            const std::string_view words = std::string_view(text).substr(span.begin, span.end - span.begin);
            starts.assign(words.size() + 1, 0);
            resources::breaks::find_words(words, starts);
            for (int n = span.begin, from = n; n < span.end; n++)
                if (starts[n - from])
                    (n <= i ? span.begin : span.end) = n;
        }
        return span;
    }

    int word_right(const std::string& text, int i) { // to the start of the next word
        const int size = (int)text.size();
        if (i < size && kind_of(character_at(text, i)) != space)
            i = word_at(text, i).end;
        while (i < size && kind_of(character_at(text, i)) == space)
            i = right_of(text, i);
        return i;
    }

    int word_left(const std::string& text, int i) {
        while (i > 0 && kind_of(character_at(text, left_of(text, i))) == space)
            i = left_of(text, i);
        return i > 0 ? word_at(text, left_of(text, i)).begin : 0;
    }

    struct t_edit { // one step that can be undone: at from, removed was replaced with added
        int from;
        std::string removed, added;
        int cursor, anchor; // before it
        bool typed;         // the next character typed right after it joins it
    };

    struct t_line {
        int begin, end;      // without its newline, or the spaces the line broke after
        bool shaped = false; // see shaping.h, where it's drawn isn't the sum of its characters
        bool back = false;   // it starts at the right side: from right to left, or without any letters in a ui from the right
    };

    struct t_state {
        int cursor = 0, anchor = 0;  // what's between them is selected
        bool line_end = false;       // where a line wraps, the cursor is at the end of it and not at the start of the next
        float goal_x = -1.f;         // up and down keep to it past shorter lines
        float scroll = 0.f;          // sideways, text_box() only
        int unit = 1;                // dragging selects characters, words (2) or lines (3)
        int unit_from = 0, unit_to = 0; // the word or line that was clicked
        bool editing = false, entered = false; // now, and ever. it still is while a menu or a dialog is open that was opened from it
        bool read_only = false, password = false;
        bool picks = false;          // the user selected something with the mouse or the keys, which platform::selected() isn't told of yet
        int drawn = -1;              // the last frame it was in
        double moved = 0.0;          // when the cursor last did, it blinks from then
        std::string composition;     // what an input method is putting together at the cursor
        double last_used = 0.0;

        std::vector<t_edit> edits;
        int undone = 0;              // of them, from the last one back

        std::string text;            // as it was last frame. the app changed it when it's another one
        int looked_at = 0;           // how far the app's was compared with it, a long one isn't all at once
        std::vector<t_line> lines;   // of text_area(), of the text with the composition in it
        const t_typeface* font = nullptr; // that they were worked out for
        int fonts_version = -1;
        float width = -1.f, font_size = 0.f;
        bool from_right = false;     // the ui was
        int composed_at = -1;        // where the composition is in them, -1 without one
        bool lines_old = true;
        int front = 0, back = 0;     // how much of the start and the end of the text didn't change since then

        // one that grows, its text comes before its place
        bool scrolls = false;        // there are more lines than it grows to
        int taken = -1;              // the frame whose keys are in it already, it can have been measured first
        widgets::t_text_result result = {}; // what those did

        void changed(int same_front, int same_back) { // all but this much at its start and its end
            front = smaller(front, same_front);
            back = smaller(back, same_back);
            lines_old = true;
        }
    };
    std::unordered_map<t_id, t_state> states;
    const double keep = 600.0;       // seconds the state of one that isn't drawn stays
    const size_t most_edits = 1000;

    float advance(t_typeface* font, unsigned int c) { return font->advance(c); } // like it's drawn, without kerning

    struct t_font {
        t_typeface* font;
        float scale, dot; // dot: how wide a password's dots are, 0 for text as it is
        float width(const std::string& text, int from, int to) const {
            float x = 0.f;
            unsigned int c;
            for (const char* at = text.data() + from, *end = text.data() + text.size(), *stop = text.data() + to; at < stop; ) {
                at += dot > 0.f ? decode(at, end, &c) : resources::fonts::next(at, end, &c);
                x += dot > 0.f ? dot : advance(font, c) * scale;
            }
            return x;
        }
        // where the letters and spaces of one or two bytes end, or don't fit before "most" anymore. x goes on with them. nearly all
        // text has nothing else, so this is fast. it stops before the last one if others follow, they may be drawn as one
        const char* plain_end(const char* at, float& x, float most) const {
            t_typeface* const from = font; // in registers, like the rest
            const float by = scale;
            float right = x;
            const auto fits = [&](unsigned int c, int length) {
                const float w = advance(from, c) * by;
                if (right + w > most || (unsigned char)at[length] >= 0xE0)
                    return false;
                right += w;
                at += length;
                return true;
            };
            for (bool more = true; more; ) {
                const unsigned int c = (unsigned char)at[0];
                if (c - 32 < 95)
                    more = fits(c, 1);
                else
                    more = c >= 0xC2 && c < 0xE0 && ((unsigned char)at[1] & 0xC0) == 0x80 && fits((c & 0x1F) << 6 | ((unsigned char)at[1] & 0x3F), 2);
            }
            x = right;
            return at;
        }
        int at(const std::string& text, int from, int to, float x, int* under) const { // the place between two characters closest to x. under: the one that's there, the last one after the end
            *under = from;
            for (int i = from; i < to; ) {
                const int next = smaller(right_of(text, i), to);
                const float w = width(text, i, next);
                if (x >= 0.f)
                    *under = i;
                if (x < w * 0.5f)
                    return i;
                x -= w;
                i = next;
            }
            return to;
        }
    };

    const resources::shaping::t_layout& layout_of(t_typeface* font, const std::string& text, const t_line& line) {
        namespace shaping = resources::shaping;
        return shaping::layout(font, std::string_view(text).substr(line.begin, line.end - line.begin), 0.f, line.back ? shaping::to_left : shaping::to_right);
    }

    // where the lines of a text area break. a line goes by what comes after its start, up to the word that doesn't fit into it
    // anymore. so after a change they're only worked out again from a few lines before it on, until one starts where one did before.
    // front and back: how much of the start and of the end of the text is the same as the last time. most: it stops when there are more
    void wrap(const std::string& text, std::vector<t_line>& lines, const t_font& font, float width, bool from_right, int front, int back, int most = INT_MAX) {
        namespace shaping = resources::shaping;
        static std::vector<t_line> made;
        static std::vector<float> widths; // of the characters of a paragraph that's shaped
        static std::vector<unsigned char> starts; // where its lines can start
        made.clear();
        const char* const start = text.data();
        const int size = (int)text.size(), size_before = lines.empty() ? 0 : lines.back().end, moved = size - size_before;
        front = smaller(front, smaller(size, size_before));
        back = smaller(back, smaller(size, size_before) - front);
        const auto paragraph_end = [&](int at) {
            const size_t newline = text.find('\n', (size_t)at);
            return newline == std::string::npos ? size : (int)newline;
        };

        int line = 0;
        float x = 0.f;
        int paragraph = 0, end = 0;
        bool shaped = false, to_left = false;

        int first = 0, last = (int)lines.size(); // the ones that take the place of these
        const auto starts_paragraph = [&](int n) { return n == 0 || start[lines[n].begin - 1] == '\n'; };
        if (front > 0) {
            first = (int)(std::upper_bound(lines.begin(), lines.end(), larger(front - 16, 0), [](int at, const t_line& line) { return at < line.begin; }) - lines.begin()) - 1;
            for (int n = 0; (n < 3 || lines[first].shaped) && !starts_paragraph(first); n++)
                first--;
        }
        const auto starts_right = [&](int from, int to) { return shaping::goes_left(std::string_view(text).substr(from, to - from), from_right); }; // a paragraph
        const auto as_before = [&](int at) { // the rest of the text, when a line starts there
            if (at < size - back)
                return false;
            const auto line = std::lower_bound(lines.begin() + first, lines.end(), at - moved, [](const t_line& line, int at) { return line.begin < at; });
            if (line == lines.end() || line->begin != at - moved)
                return false;
            // what's shaped goes by all of its paragraph, this can be in the middle of one or have been. so does the side it starts at
            if (start[at - 1] != '\n' ? line->shaped || made.back().shaped || line->back != to_left
                : at == size - back && (line->shaped || (from_right && line->back != starts_right(at, paragraph_end(at)))))
                return false;
            last = (int)(line - lines.begin());
            return true;
        };

        const auto start_paragraph = [&](int at) {
            paragraph = at;
            end = paragraph_end(at);
            shaped = shaping::needed(start + at, start + end);
            to_left = false;
            if (shaped || from_right) {
                const size_t newline = at > 0 ? text.rfind('\n', (size_t)at - 1) : std::string::npos; // it can begin before
                to_left = starts_right(newline == std::string::npos ? 0 : (int)newline + 1, end);
            }
            if (!shaped)
                return;
            const shaping::t_layout& all = shaping::layout(font.font, std::string_view(text).substr(at, end - at), 0.f, to_left ? shaping::to_left : shaping::to_right);
            widths.assign(end - at, 0.f);
            for (const shaping::t_part& part : all.parts)
                widths[part.begin] = part.right - part.left;
            resources::breaks::find(std::string_view(text).substr(at, end - at), starts);
        };
        const auto next_line = [&](int ends, int next) { // false when the rest is known
            made.push_back({ line, ends, shaped, to_left });
            line = next;
            x = 0.f;
            return (int)made.size() <= most && !as_before(next);
        };

        line = lines.empty() ? 0 : lines[first].begin;
        start_paragraph(line);
        if (!lines.empty() && !starts_paragraph(first) && (shaped || to_left != lines[first].back)) { // it wasn't before
            while (!starts_paragraph(first))
                first--;
            start_paragraph(line = lines[first].begin);
        }
        bool more = true;
        for (int i = line; more; ) {
            if (!shaped)
                i = (int)(font.plain_end(start + i, x, width) - start);
            if (i == size) {
                made.push_back({ line, size, shaped, to_left });
                break;
            }
            unsigned int c = (unsigned char)start[i];
            if (c == '\n') {
                more = next_line(i, i + 1);
                i = line;
                if (more)
                    start_paragraph(line);
                continue;
            }
            const int length = c < 0x80 && (unsigned char)start[i + 1] < 0x80 ? 1 : resources::fonts::next(start + i, start + end, &c); // half a character doesn't take the newline after it with it
            const float w = (shaped ? widths[i - paragraph] : advance(font.font, c)) * font.scale;
            if (x + w > width && i > line && c != ' ' && c != '\t') { // spaces hang over the end
                int next = i;
                if (shaped)
                    while (next > line && !starts[next - paragraph])
                        next--;
                else
                    next = resources::breaks::last(text, line, i);
                if (next == line) // a word longer than a line, it's cut between two letters
                    for (next = i; next > line && inside(text, next); )
                        next = previous_character(text, next);
                if (next > line) {
                    int ends = next;
                    while (ends > line && (start[ends - 1] == ' ' || start[ends - 1] == '\t'))
                        ends--;
                    more = next_line(ends, next);
                    i = line;
                    continue;
                }
            }
            x += w;
            i += length;
        }

        if (moved != 0)
            for (int n = last; n < (int)lines.size(); n++) {
                lines[n].begin += moved;
                lines[n].end += moved;
            }
        const int added = (int)made.size() - (last - first);
        if (added > 0)
            lines.insert(lines.begin() + last, added, t_line());
        else
            lines.erase(lines.begin() + last + added, lines.begin() + last);
        std::copy(made.begin(), made.end(), lines.begin() + first);
    }

    void clean(std::string& out, const std::string& in, bool lines, const widgets::t_text_options& options) { // what may be typed or pasted
        unsigned int c;
        for (const char* at = in.data(), *end = at + in.size(); at < end; ) {
            at += decode(at, end, &c);
            if (c == '\r')
                continue;
            if (c == '\n' && !lines)
                c = ' ';
            if ((c < 32 && c != '\n' && c != '\t') || c == 127 || (options.allow && !options.allow(c)))
                continue;
            write_character(out, c);
        }
    }

    // how many bytes at the start, or at the end, are the same in both. at most "most"
    int same_front(const std::string& a, const std::string& b, int most) {
        int n = 0;
        while (n + 256 <= most && memcmp(a.data() + n, b.data() + n, 256) == 0)
            n += 256;
        while (n < most && a[n] == b[n])
            n++;
        return n;
    }
    int same_back(const std::string& a, const std::string& b, int most) {
        const char* const a_end = a.data() + a.size(), * const b_end = b.data() + b.size();
        int n = 0;
        while (n + 256 <= most && memcmp(a_end - n - 256, b_end - n - 256, 256) == 0)
            n += 256;
        while (n < most && a_end[-n - 1] == b_end[-n - 1])
            n++;
        return n;
    }

    int count(std::string_view text) { // characters
        int n = 0;
        for (const char c : text)
            n += ((unsigned char)c & 0xC0) != 0x80;
        return n;
    }

    enum e_does { types, completes, undoes, redoes, cuts, copies, pastes, erases, selects_all };
    struct t_put_in { // by the app or a menu, for the next frame of a text box
        t_id box;
        e_does does;
        std::string text;
        bool space; // after a word that's completed
        int frame;
        bool is_for(t_id id) const { return box == id && frame >= core::frame() - 1; } // it isn't typed much later into one that wasn't there
    };
    std::vector<t_put_in> to_put_in;
    t_id typed_last = 0; // the box that was typed into, a menu is about that one

    struct t_editor { // changes the text of one box, and knows where its lines are
        const t_id id;
        t_state& state;
        std::string& text;
        const widgets::t_text_options& options;
        const bool area;                // text_area(), otherwise it's one line
        const t_font font;
        const float width, line_height; // the room there is for a line, and how tall one is
        const bool from_right;          // the ui is
        widgets::t_text_result result = {};

        int from() const { return smaller(state.cursor, state.anchor); }
        int to() const { return larger(state.cursor, state.anchor); }

        void move(int cursor, bool select, bool line_end = false) {
            state.cursor = cursor;
            if (!select)
                state.anchor = cursor;
            state.line_end = line_end;
            state.goal_x = -1.f;
            state.moved = ui::time;
            if (state.undone == 0 && !state.edits.empty())
                state.edits.back().typed = false; // what's typed from here on is undone by itself
        }

        void put(int first, int size, const std::string& with) { // in place of what's there
            text.replace(first, size, with);
            state.text.replace(first, size, with);
            state.changed(first, (int)text.size() - first - (int)with.size());
            state.unit = 1; // the word the mouse may still hold isn't there anymore
            result.changed = true;
        }

        void replace(int first, int last, std::string with, bool typed = false) {
            if (options.max_length > 0 && (int)(text.size() + with.size()) - (last - first) > options.max_length) { // there are never more characters than bytes
                const int room = options.max_length - (count(text) - count(text.substr(first, last - first)));
                int end = 0;
                for (int n = 0; n < room && end < (int)with.size(); n++)
                    end = next_character(with, end);
                with.resize(end);
            }
            if (first == last && with.empty())
                return;
            state.edits.resize(state.edits.size() - state.undone);
            state.undone = 0;
            // typing on is one step up to the end of a word, so is erasing on
            t_edit* before = typed && !state.edits.empty() && state.edits.back().typed ? &state.edits.back() : nullptr;
            const bool added = before && first == last && !before->added.empty() && before->from + (int)before->added.size() == first && !(before->added.back() == ' ' && with[0] != ' ');
            const bool erased = before && with.empty() && before->added.empty();
            if (added)
                before->added += with;
            else if (erased && last == before->from) {
                before->removed.insert(0, text, first, last - first);
                before->from = first;
            }
            else if (erased && first == before->from)
                before->removed.append(text, first, last - first);
            else {
                if (state.edits.size() >= most_edits)
                    state.edits.erase(state.edits.begin(), state.edits.begin() + most_edits / 10);
                state.edits.push_back({ first, text.substr(first, last - first), with, state.cursor, state.anchor, typed });
            }
            put(first, last - first, with);
            place(first + (int)with.size());
        }

        void place(int cursor, int anchor = -1) { // after a change
            state.cursor = cursor;
            state.anchor = anchor < 0 ? cursor : anchor;
            state.line_end = false;
            state.goal_x = -1.f;
            state.moved = ui::time;
        }

        void insert(const std::string& what, bool typed = false) {
            std::string kept;
            clean(kept, what, area, options);
            if (!kept.empty())
                replace(from(), to(), std::move(kept), typed);
        }

        void undo() {
            if (state.undone >= (int)state.edits.size())
                return;
            const t_edit& edit = state.edits[state.edits.size() - ++state.undone];
            put(edit.from, (int)edit.added.size(), edit.removed);
            place(edit.cursor, edit.anchor);
        }

        void redo() {
            if (state.undone == 0)
                return;
            t_edit& edit = state.edits[state.edits.size() - state.undone--];
            edit.typed = false;
            put(edit.from, (int)edit.removed.size(), edit.added);
            place(edit.from + (int)edit.added.size());
        }

        void copy() {
            if (from() != to() && !options.password)
                platform::set_clipboard(text.substr(from(), to() - from()));
        }

        void paste() {
            if (!input::paste_first || !input::paste_first(id))
                insert(platform::clipboard());
        }

        void act(e_does what) { // of the keys and the menu
            const bool selected = state.cursor != state.anchor;
            if (what == copies || what == cuts)
                copy();
            if (what == selects_all) {
                move((int)text.size(), false);
                state.anchor = 0;
                state.picks = true;
            }
            if (options.read_only)
                return;
            if (selected && (what == erases || (what == cuts && !options.password)))
                replace(from(), to(), "");
            else if (what == pastes)
                paste();
            else if (what == undoes)
                undo();
            else if (what == redoes)
                redo();
        }

        void follow(int front, int back) { // the app changed the text, all but this much at its start and its end
            const int size = (int)text.size(), before = (int)state.text.size();
            const bool goes_along = state.editing && state.cursor == state.anchor; // behind what was put in where it is: a word that was completed, a number that got a space
            if (goes_along && (before == 0 || front < before))
                state.moved = ui::time;
            const auto valid = [&](int i) { // where it was in the text, not how far from its start
                i = i > before - back || (goes_along && i == before - back) ? i + size - before : smaller(i, size - back);
                while (i > 0 && i < size && ((unsigned char)text[i] & 0xC0) == 0x80)
                    i--;
                return i;
            };
            state.cursor = valid(state.cursor);
            state.anchor = valid(state.anchor);
            state.unit_from = valid(state.unit_from);
            state.unit_to = valid(state.unit_to);
            state.edits.clear();
            state.undone = 0;
            state.text.replace(front, before - front - back, text, front, size - front - back);
            state.changed(front, back);
        }

        void look(int first, int last) { // whether the app changed it. of an area those lines show
            // reading a megabyte takes longer than the rest of the ui. so of a long text only what shows is looked at, and another piece
            // of it in each frame. what the app changes in place somewhere else is found some frames later
            const int size = (int)text.size(), before = (int)state.text.size(), piece = 1 << 15;
            const auto same = [&](int from, int to) { return from >= to || memcmp(text.data() + from, state.text.data() + from, to - from) == 0; };
            bool same_start = size >= before; // it's the same one, or that and something added to its end
            if (same_start && (!area || before <= piece || other_size() || state.composed_at >= 0))
                same_start = same(0, before);
            else if (same_start) {
                const int from = state.looked_at < before ? state.looked_at : 0, to = smaller(from + piece, before);
                same_start = same(from, to) && same(state.lines[first].begin, state.lines[last].end) && (size == before || same(before - piece, before));
                state.looked_at = to;
            }
            if (!same_start) {
                const int both = smaller(size, before), front = same_front(text, state.text, both);
                follow(front, same_back(text, state.text, both - front));
            }
            else if (size > before)
                follow(before, 0);
        }

        static float room_in(float width) { return width - 2.f * style::scale; } // for letters, the cursor has some at the end of a line
        bool other_size() const { return state.width != width || state.font_size != line_height || state.font != font.font || state.fonts_version != resources::fonts::version || state.from_right != from_right; } // than the lines were worked out for

        int composed_in(const std::string& of) const { return &of == &text ? -1 : state.cursor; } // where, -1 when it's the text alone
        bool lines_known(const std::string& of) const { return !state.lines_old && !other_size() && state.composed_at == composed_in(of); }

        void lines_of(const std::string& of) { // the text, or that with what's put together in it
            if (!area) {
                t_line all = { 0, (int)of.size() };
                all.shaped = !options.password && resources::shaping::needed(of.data(), of.data() + of.size());
                all.back = options.password ? from_right : (all.shaped || from_right) && resources::shaping::goes_left(of, from_right);
                state.lines.assign(1, all);
                return;
            }
            if (lines_known(of))
                return;
            if (other_size())
                state.changed(0, 0);
            const int composed_at = composed_in(of);
            // what's put together there comes and goes without the text changing
            const int front = composed_at < 0 ? INT_MAX : composed_at, back = composed_at < 0 ? INT_MAX : (int)text.size() - composed_at;
            state.changed(front, back);
            wrap(of, state.lines, font, room_in(width), from_right, state.front, state.back);
            state.front = front;
            state.back = back;
            state.lines_old = false;
            state.composed_at = composed_at;
            state.width = width;
            state.font_size = line_height;
            state.font = font.font;
            state.fonts_version = resources::fonts::version;
            state.from_right = from_right;
        }

        int line_of(int i) const { // the cursor's, or where it was
            const auto after = std::upper_bound(state.lines.begin(), state.lines.end(), i, [](int at, const t_line& line) { return at < line.begin; });
            int line = larger((int)(after - state.lines.begin()) - 1, 0);
            if (state.line_end && line > 0 && state.lines[line].begin == i)
                line--;
            return line;
        }
        float line_width(const std::string& of, const t_line& l) const { return l.shaped ? layout_of(font.font, of, l).width * font.scale : font.width(of, l.begin, l.end); }
        float line_left(const std::string& of, const t_line& l) const { return l.back ? larger(0.f, whole(width - line_width(of, l))) : 0.f; }
        float x_of(const std::string& of, int i, int line) const {
            const t_line& l = state.lines[line];
            if (!l.shaped)
                return line_left(of, l) + font.width(of, l.begin, larger(i, l.begin));
            const resources::shaping::t_layout& all = layout_of(font.font, of, l);
            return line_left(of, l) + all.place(all.lines[0], clamp(i, l.begin, l.end) - l.begin) * font.scale;
        }
        int at_x(const std::string& of, const t_line& l, float x, int* under) const { // like t_font::at()
            x -= line_left(of, l);
            if (!l.shaped)
                return font.at(of, l.begin, l.end, x, under);
            const resources::shaping::t_layout& all = layout_of(font.font, of, l);
            const auto start = [&](float at) { // of the character it's in
                int i = l.begin + (int)at;
                while (i > l.begin && (i >= l.end || ((unsigned char)of[i] & 0xC0) == 0x80 || inside(of, i)))
                    i--;
                return i;
            };
            *under = start(all.at(all.lines[0], (x + 0.5f) / font.scale)); // in the middle of the pixel, an edge belongs to two
            const float at = all.at(all.lines[0], x / font.scale);
            const int i = start(at), next = smaller(right_of(of, i), l.end);
            return at - (i - l.begin) < (next - l.begin) - at ? i : next;
        }
        template<class T> void each_piece(const std::string& of, const t_line& l, int from, int to, const T& piece) const { // where the characters between them are, from left to right. in a line that goes both ways it's several places
            from = larger(from, l.begin);
            to = smaller(to, l.end);
            const float left = line_left(of, l);
            if (!l.shaped) {
                if (to > from) {
                    const float x = left + font.width(of, l.begin, from);
                    piece(x, x + font.width(of, from, to));
                }
                return;
            }
            float start = 0.f, end = -1.f;
            for (const resources::shaping::t_part& part : layout_of(font.font, of, l).parts) {
                const int first = larger(from - l.begin, part.begin), last = smaller(to - l.begin, part.end);
                if (last <= first)
                    continue;
                const float each = (part.right - part.left) / (part.end - part.begin);
                const float a = part.back ? part.right - (last - part.begin) * each : part.left + (first - part.begin) * each, b = a + (last - first) * each;
                if (end >= 0.f && a > end + 0.01f) {
                    piece(left + start * font.scale, left + end * font.scale);
                    end = -1.f;
                }
                if (end < 0.f)
                    start = a;
                end = b;
            }
            if (end >= 0.f)
                piece(left + start * font.scale, left + end * font.scale);
        }

        void take(const input::t_typed& typed, int page) { // a key, or a character. page: how many lines page down goes
            const bool command = typed.control && !typed.alt; // altgr is both
            if (!typed.character && !input::focused()) // letters still come, an input method finishes a word when the window loses the focus
                return;
            if (typed.character) {
                if (options.read_only || command)
                    return;
                std::string character;
                write_character(character, typed.character);
                insert(character, true);
                return;
            }
            const bool selected = state.cursor != state.anchor;
            const auto remove = [&](int until) { // the selection, or up to there
                if (!options.read_only)
                    replace(selected ? from() : smaller(state.cursor, until), selected ? to() : larger(state.cursor, until), "", !selected);
            };
            const auto left = [&] { return !command ? left_of(text, state.cursor) : options.password ? 0 : word_left(text, state.cursor); };
            const auto right = [&] { return !command ? right_of(text, state.cursor) : options.password ? (int)text.size() : word_right(text, state.cursor); };
            const auto vertical = [&](int by) {
                lines_of(text);
                const int line = line_of(state.cursor), to = line + by;
                const float x = state.goal_x >= 0.f ? state.goal_x : x_of(text, state.cursor, line);
                if (to < 0 || to >= (int)state.lines.size())
                    move(to < 0 ? 0 : (int)text.size(), typed.shift);
                else {
                    int under;
                    const int i = at_x(text, state.lines[to], x, &under);
                    move(i, typed.shift, to + 1 < (int)state.lines.size() && state.lines[to + 1].begin == i);
                }
                state.goal_x = x;
            };
            const auto sideways = [&](bool forward) { // left goes on in a line from right to left
                lines_of(text);
                const t_line& line = state.lines[line_of(state.cursor)];
                forward ^= line.shaped && line.back;
                if (selected && !typed.shift && !command)
                    move(forward ? to() : from(), false);
                else
                    move(forward ? right() : left(), typed.shift);
            };
            switch (typed.key) {
            case keys::left: sideways(false); break;
            case keys::right: sideways(true); break;
            case keys::up: if (area) vertical(-1); break;
            case keys::down: if (area) vertical(1); break;
            case keys::page_up: if (area) vertical(-page); break;
            case keys::page_down: if (area) vertical(page); break;
            case keys::home: case keys::end: {
                const bool end = typed.key == keys::end;
                if (command || !area) {
                    move(end ? (int)text.size() : 0, typed.shift);
                    break;
                }
                lines_of(text);
                const int line = line_of(state.cursor);
                const int to = end ? state.lines[line].end : state.lines[line].begin;
                move(to, typed.shift, end && line + 1 < (int)state.lines.size() && state.lines[line + 1].begin == to);
                break;
            }
            case keys::backspace: remove(command ? left() : erased_from(text, state.cursor)); break;
            case keys::del:
                if (typed.shift && !command)
                    copy();
                if (!typed.shift || (selected && !options.password))
                    remove(right());
                break;
            case keys::insert:
                if (command)
                    copy();
                else if (typed.shift && !options.read_only)
                    paste();
                break;
            case keys::enter:
                if (area && !(options.enter_submits ? !typed.shift : command)) {
                    if (!options.read_only)
                        insert("\n");
                }
                else
                    result.submitted = true;
                break;
            case 'A': if (command) act(selects_all); break;
            case 'C': if (command) act(copies); break;
            case 'X': if (command) act(cuts); break;
            case 'V': if (command) act(pastes); break;
            case 'Z': if (command) act(typed.shift ? redoes : undoes); break;
            case 'Y': if (command) act(redoes); break;
            }
        }

        std::string_view word() const { // what's before the cursor up to a space, none when it's too long to be one
            const int most = 256;
            int begin = state.cursor;
            while (begin > 0 && state.cursor - begin <= most && kind_of(character_at(text, previous_character(text, begin))) != space)
                begin = previous_character(text, begin);
            return state.cursor - begin > most ? std::string_view() : std::string_view(text).substr(begin, state.cursor - begin);
        }

        void complete(const std::string& with, bool space) { // the word at the cursor
            const bool has_space = space && state.cursor < (int)text.size() && text[state.cursor] == ' ';
            std::string kept;
            clean(kept, space && !has_space ? with + ' ' : with, area, options);
            replace(state.cursor - (int)word().size(), state.cursor, std::move(kept));
            if (has_space)
                place(state.cursor + 1);
        }

        bool take_given() { // a whole text from a screen reader, what the app puts in and what was picked in a menu. true when it's another text then
            if (core::disabled || core::trial)
                return false;
            const bool before = std::exchange(result.changed, false);
            if (std::string given, kept; !options.read_only && accessibility::given_text(id, &given)) {
                clean(kept, given, area, options);
                replace(0, (int)text.size(), std::move(kept));
            }
            for (const t_put_in& one : to_put_in)
                if (one.is_for(id)) {
                    if (!state.entered) // the cursor is nowhere yet
                        place((int)text.size());
                    if (one.does != types && one.does != completes) {
                        act(one.does);
                        core::edit(id); // it goes on where the menu was opened
                    }
                    else if (!options.read_only)
                        one.does == completes ? complete(one.text, one.space) : insert(one.text);
                }
            std::erase_if(to_put_in, [&](const t_put_in& one) { return one.box == id; });
            const bool given = result.changed;
            result.changed |= before;
            return given;
        }

        void take_typed(int page) { // this frame's, and what an input method is putting together
            const int from_before = from(), to_before = to();
            for (const input::t_typed& typed : input::typed())
                take(typed, page);
            state.picks |= from() != from_before || to() != to_before;
            const std::string& composing = options.read_only ? std::string() : input::composition();
            if (composing != state.composition) {
                if (state.composition.empty() && from() != to()) // it takes the place of what's selected
                    replace(from(), to(), "");
                state.composition = composing;
                state.moved = ui::time;
                state.lines_old = true;
            }
        }

        const std::string& shown() const { // the text with that in it
            static std::string composed;
            if (state.composition.empty())
                return text;
            composed = text;
            composed.insert(state.cursor, state.composition);
            return composed;
        }
    };

    double checked = 0.0;
    void forget() { // the states of boxes that are gone
        if (ui::time - checked < 10.0)
            return;
        checked = ui::time;
        std::erase_if(states, [](const auto& entry) { return ui::time - entry.second.last_used > keep; });
    }
}

std::pair<int, int> celosia::accessibility::word_at(const std::string& text, int at, bool letter) {
    at = clamp(at, 0, (int)text.size());
    if (letter)
        return { at, right_of(text, at) };
    const bool between = at == (int)text.size() || kind_of(character_at(text, at)) == space; // the spaces after a word go with it
    return { between ? word_left(text, at) : ::word_at(text, at).begin, word_right(text, at) };
}

static constexpr std::string_view bullet = "\xE2\x80\xA2";
static const std::string& dots_of(const std::string& password) { // what's said of it, as much as shows: how long it is
    static std::string dots;
    dots.clear();
    for (int i = count(password); i > 0; i--)
        dots += bullet;
    return dots;
}

static float full(float width) { return whole(width + 0.001f); } // of the lines. what's left of a size that was scaled can be 45.9999

static bool more_lines_than(int most, const std::string& text, const t_font& font, float width) {
    static std::vector<t_line> lines;
    lines.clear();
    wrap(text, lines, font, t_editor::room_in(width), core::mirrored(), 0, 0, most);
    return (int)lines.size() > most;
}

// how many lines one that grows shows this frame. what's typed is in them already, so it never is a frame behind
static int lines_shown(t_id id, t_id surface, std::string* text, int rows, const widgets::t_text_options& options, const t_font& font, float width, float line_height) {
    t_state& state = states[id];
    state.last_used = ui::time;
    const auto shown = [&] { return clamp((int)state.lines.size(), rows, options.max_lines); };
    const auto editor = [&] { return t_editor{ id, state, *text, options, true, font, full(width - (state.scrolls ? style::scrollbar::width : 0.f)), line_height, core::mirrored() }; };
    if (state.taken != core::frame() && !core::trial) {
        state.taken = core::frame();
        t_editor now = editor();
        const core::t_surface* const s = core::find(surface);
        const int first = s ? (int)(s->scroll / line_height) : 0, last = (int)state.lines.size() - 1;
        now.look(smaller(first, last), smaller(first + options.max_lines, last));
        now.take_given();
        if (core::edited() == id && !core::disabled)
            now.take_typed(larger(shown() - 1, 1));
        state.result = now.result;
    }
    // the scrollbar takes room from the lines, so it can be that all of them only show without it
    if (const t_editor now = editor(); !now.lines_known(now.shown()) || state.scrolls != ((int)state.lines.size() > options.max_lines))
        state.scrolls = more_lines_than(options.max_lines, now.shown(), font, full(width));
    t_editor now = editor();
    now.lines_of(now.shown());
    return shown();
}

static void put_in(t_id box, e_does does, std::string_view text = {}, bool space = false) {
    std::erase_if(to_put_in, [](const t_put_in& one) { return one.frame < core::frame() - 1; });
    to_put_in.push_back({ box, does, std::string(text), space, core::frame() });
    ui::animate(); // the next frame has it
}

enum e_holds { holds_text, holds_number, holds_new_number }; // new: it was stepped to
static widgets::t_text_result edit_text(const char* label, std::string* text, int rows, const widgets::t_text_options& options, e_holds holds) {
    const bool area = rows > 0, grows = area && options.max_lines > rows;
    const t_vec2 padding = style::frame::size_padding, inner = style::general::inner_spacing;
    const float rounding = (float)style::general::rounding, scale = style::scale;
    const float line_height = core::font_size();
    const t_id id = core::id(label);
    const bool from_right = core::mirrored(); // the text isn't, it's all in a from_left
    const t_vec2 label_size = render::text::size(label, render::text::label_end(label));
    const float width = core::item_size(t_vec2(options.width, 0.f), core::item_width(label_size.x), 0.f).x;
    const t_font font{ core::font(), core::font_size() / core::font()->size, options.password ? whole(line_height * 0.5f) : 0.f };
    const t_id surface_id = area ? hash("##text", id) : 0;
    const float room = whole(width) - padding.x * 2.f; // for the lines of one that grows
    if (grows)
        rows = lines_shown(id, surface_id, text, rows, options, font, room, line_height);
    const t_rect frame(core::cursor(), core::cursor() + t_vec2(width, line_height * larger(rows, 1) + padding.y * 2.f));
    const t_rect total(frame.min, frame.max + t_vec2(label_size.x > 0.f ? inner.x + label_size.x : 0.f, 0.f));
    core::layout(total, padding.y);
    const bool visible = core::add(total, id, core::item_text);
    if (core::measuring())
        return {};
    accessibility::item(accessibility::e_role::text_box, label, { .value = !accessibility::active ? nullptr : options.password ? dots_of(*text).c_str() : text->c_str(), .help = options.hint,
        .state = (options.password ? accessibility::state_password : 0u) | (options.read_only ? accessibility::state_read_only : 0u) | (area ? accessibility::state_lines : 0u) });
    const auto found = states.find(id);
    const bool gets_some = std::any_of(to_put_in.begin(), to_put_in.end(), [&](const t_put_in& one) { return one.is_for(id); });
    if (!visible && core::reached != id && !core::editing(id) && !gets_some && (found == states.end() || !found->second.editing))
        return grows ? std::exchange(found->second.result, {}) : widgets::t_text_result();

    const style::t_look::t_text_box& look = style::themes::active.text_box;
    if (visible) { // under the scrollbar, so before what's hovered is known
        const effects::t_shape shape = style::fills::frame ? effects::t_shape{ rounding, animations::get(animations::key("text_box_hover", id)), animations::get(animations::key("text_box_held", id)), 1.f, look.fill.get() } : effects::t_shape{};
        if (!effects::draw(core::drawlist(), frame.min, frame.max, style::fills::frame, shape))
            core::drawlist()->fill_rect(frame.min, frame.max, look.fill, rounding);
    }

    // the part that scrolls is a surface of its own, on the frame
    core::t_surface* surface = nullptr;
    if (area) {
        const style::scoped track(style::themes::active.scrollbar.track, look.fill); // it's on the frame, not on a panel
        const style::scoped grab(style::themes::active.scrollbar.grab, look.scrollbar);
        surface = core::begin_surface(surface_id, core::t_surface::scroll_area, frame.min, whole(frame.size()), padding, grows ? whole(found->second.lines.size() * line_height) : -1.f);
        accessibility::drawing(id);
    }
    bool hovered, held;
    core::button(frame, id, &hovered, &held, core::item_text);
    const bool clicked = core::activated(id) && input::mouse_clicked(input::left), menu_clicked = hovered && input::mouse_clicked(input::right);
    std::string selected; // in any program, on linux the middle button types it
    if (hovered && input::mouse_clicked(input::middle) && !options.read_only && !core::trial)
        selected = platform::selected();
    if (!selected.empty())
        core::edit(id);
    const bool pastes_there = !selected.empty(), editing = core::editing(id);
    const bool waits = !editing && found != states.end() && found->second.editing && core::popup_opener() == id; // for a menu or a dialog to close, it's typed into again then
    const bool in_menu = waits && core::modal_level() <= core::popup_level();
    if (style::fills::frame) {
        animations::set(animations::key("text_box_hover", id), hovered ? 1.f : 0.f, style::themes::active.color_speed);
        animations::set(animations::key("text_box_held", id), held || editing || in_menu ? 1.f : 0.f, style::themes::active.color_speed); // also while it's typed into, the shader can show that
    }
    if (hovered || held)
        ui::cursor = ui::cursor_text;

    // one that was never typed in has nothing to keep, but for where the lines of an area break
    static t_state nothing;
    nothing.scroll = 0.f;
    t_state& state = area || editing || found != states.end() || core::reached == id || gets_some ? states[id] : nothing;
    state.last_used = ui::time;
    state.read_only = options.read_only;
    state.password = options.password;
    state.drawn = core::frame();
    forget();
    const t_vec2 text_min = area ? surface->cursor_start : frame.min + padding;
    const float text_width = grows ? room - (state.scrolls ? style::scrollbar::width : 0.f) : area ? surface->work.width() : frame.width() - padding.x * 2.f;
    t_editor editor{ id, state, *text, options, area, font, full(text_width), line_height, from_right };
    const auto line_at = [&](float y) { return clamp((int)floorf((y - text_min.y) / line_height), 0, (int)state.lines.size() - 1); };

    if (grows)
        editor.result = std::exchange(state.result, {});
    else if (&state != &nothing) {
        const t_drawlist* const view = core::drawlist();
        editor.look(line_at(view->clip().min.y), line_at(view->clip().max.y));
        if (holds == holds_new_number) { // what's typed next replaces it
            state.anchor = 0;
            state.cursor = (int)text->size();
        }
    }

    const float cursor_width = larger(1.f, look.cursor_width * scale);
    const auto place_at = [&](t_vec2 pos, bool* line_end, int* under) { // in the text, from a place in the window
        const int line = line_at(pos.y);
        const t_line& l = state.lines[line];
        const int i = editor.at_x(*text, l, pos.x - text_min.x + state.scroll, under);
        *line_end = line + 1 < (int)state.lines.size() && state.lines[line + 1].begin == i;
        return i;
    };

    // what an input method was still putting together when the keyboard left is typed after all
    if (!editing && !state.composition.empty() && !core::trial) {
        if (!options.read_only)
            editor.insert(state.composition);
        state.composition.clear();
        state.lines_old = true;
    }

    const bool given = (holds == holds_text || editing) && !grows && &state != &nothing && editor.take_given();
    if (editing && !state.editing) {
        state.moved = ui::time;
        if (!clicked && !menu_clicked && !pastes_there && !area && !given) // the keyboard came here, typing replaces what's there
            editor.move((int)text->size(), false), state.anchor = 0;
    }
    if (int first, last; editing && accessibility::given_selection(id, &first, &last)) {
        const auto place = [&](int i) { // the text may be another one by now, and of a password only the dots are known
            const int size = (int)text->size();
            const auto inside = [&](int at) { return at > 0 && at < size && ((unsigned char)(*text)[at] & 0xC0) == 0x80; }; // a character
            int at = options.password ? 0 : clamp(i, 0, size);
            for (int dots = options.password ? i / (int)bullet.size() : 0; dots > 0 && at < size; dots--)
                for (at++; inside(at); at++);
            while (inside(at))
                at--;
            return at;
        };
        editor.move(place(first), false);
        editor.move(place(last), true);
    }
    if ((clicked || menu_clicked || pastes_there) && !state.composition.empty()) { // it stays where it was put together
        editor.insert(state.composition);
        state.composition.clear();
        input::end_composition();
    }

    if (editing && (clicked || held || menu_clicked || pastes_there)) {
        const core::from_left as_it_reads(text_min.x, text_min.x + text_width);
        editor.lines_of(*text);
        bool line_end;
        int under;
        const int at = place_at(input::mouse_pos(), &line_end, &under);
        const auto unit = [&](int i, int* first, int* last) { // the word or line it's in
            if (state.unit == 2 && !options.password) {
                const int size = (int)text->size();
                if (i == size || (*text)[i] == '\n')
                    i = i > 0 && (*text)[left_of(*text, i)] != '\n' ? left_of(*text, i) : i;
                const t_span word = word_at(*text, i);
                *first = word.begin;
                *last = word.end;
            }
            else {
                const size_t before = i > 0 && !options.password ? text->rfind('\n', (size_t)i - 1) : std::string::npos;
                const size_t after = options.password ? std::string::npos : text->find('\n', (size_t)i);
                *first = before == std::string::npos ? 0 : (int)before + 1;
                *last = after == std::string::npos ? (int)text->size() : (int)after + 1;
            }
        };
        state.picks |= held;
        if (pastes_there) {
            editor.move(at, false, line_end);
            put_in(id, types, selected);
        }
        else if (menu_clicked) { // on what's selected it's about that
            if (under < editor.from() || under >= editor.to())
                editor.move(at, false, line_end);
        }
        else if (clicked) {
            state.unit = smaller(input::mouse_clicks(input::left), 3);
            if (state.unit == 1)
                editor.move(at, input::key_down(keys::shift), line_end);
            else {
                unit(under, &state.unit_from, &state.unit_to);
                editor.move(state.unit_to, false);
                state.anchor = state.unit_from;
            }
        }
        else if (state.unit == 1) {
            if (at != state.cursor)
                editor.move(at, true, line_end);
        }
        else { // on from the word that was clicked, whole words at a time
            int first, last;
            unit(under, &first, &last);
            const bool back = first < state.unit_from;
            const int cursor = back ? first : larger(last, state.unit_to);
            if (cursor != state.cursor) {
                editor.move(cursor, true);
                state.anchor = back ? state.unit_to : state.unit_from;
            }
        }
    }

    if (editing && !grows)
        editor.take_typed(larger(rows - 1, 1));
    if (editing) {
        core::typed_into = area ? nullptr : text->data();
        typed_last = id;
    }
    if (editing && state.picks && !held && !core::trial) {
        state.picks = false;
        if (editor.from() != editor.to() && !options.password)
            platform::set_selected(text->substr(editor.from(), editor.to() - editor.from()));
    }
    const bool left_now = state.editing && !editing && !waits;
    state.editing = editing || waits;
    state.entered |= editing;
    if (accessibility::active && state.editing) {
        const auto place = [&](int i) { return options.password ? count(std::string_view(*text).substr(0, (size_t)i)) * (int)bullet.size() : i; };
        accessibility::text_state(options.password ? dots_of(*text) : *text, place(state.cursor), place(state.anchor));
    }

    const std::string* const shown = &editor.shown();
    const int cursor = state.cursor + (state.composition.empty() ? 0 : input::composition_cursor());
    editor.lines_of(*shown);

    // the cursor stays in view
    t_rect cursor_rect;
    t_vec2 menu_at; // under it, in the window
    if (editing) {
        const int line = editor.line_of(cursor);
        const t_line& in = state.lines[line];
        const float before = in.back && (in.shaped || in.begin == in.end) ? cursor_width : 0.f; // it's on the side the text goes on at, and doesn't cover what was just typed
        const float x = (area ? smaller(editor.x_of(*shown, cursor, line), text_width) : editor.x_of(*shown, cursor, line)) - before; // the spaces a line broke after go on past the edge
        if (core::trial) // it stays where it is
            ;
        else if (!area) {
            const float all = editor.line_width(*shown, in) + cursor_width - before;
            state.scroll = clamp(state.scroll, x + cursor_width - text_width, x);
            state.scroll = whole(clamp(state.scroll, 0.f, larger(0.f, all - text_width) + 0.99f));
        }
        else if (state.moved == ui::time) {
            const float top = line * line_height, height = surface->size.y - padding.y * 2.f;
            surface->scroll_max = larger(0.0, (double)(state.lines.size() * line_height - height)); // a line that was just added is part of it
            surface->scroll_target = clamp(clamp(surface->scroll_target, (double)(top + line_height - height), (double)top), 0.0, surface->scroll_max);
        }
        const t_vec2 pos(whole(text_min.x + x - state.scroll), text_min.y + line * line_height);
        cursor_rect = t_rect(pos, pos + t_vec2(cursor_width, line_height));
        const core::from_left as_it_reads(text_min.x, text_min.x + text_width);
        menu_at = core::in_window(t_vec2(pos.x, clamp(pos.y + line_height, frame.min.y, frame.max.y)));
        if (!options.password && !options.read_only) // input methods show what's typed, and learn from it
            core::text_cursor(cursor_rect);
    }
    else if (!area) // it shows where the text starts
        state.scroll = state.lines[0].shaped && state.lines[0].back ? whole(larger(0.f, editor.line_width(*shown, state.lines[0]) - text_width)) : 0.f;

    if (visible) {
        t_drawlist* drawlist = core::drawlist();
        t_drawlist* under = area ? &surface->parent->drawlist : drawlist;
        const t_color border = animations::set(animations::key("text_box_border", id), (editing || in_menu ? look.border_editing : look.border.get(hovered, held)).get(), style::themes::active.color_speed);
        if (!style::fills::frame.has_edge())
            under->rect(frame.min, frame.max, border, rounding, style::frame::border_size);
        if (label_size.x > 0.f)
            render::text::draw(under, t_vec2(frame.max.x + inner.x, frame.min.y + padding.y), look.text, label, render::text::label_end(label));

        const core::from_left as_it_reads(text_min.x, text_min.x + text_width);
        const float edge = style::frame::border_size;
        const t_rect clip(t_vec2(text_min.x - cursor_width, frame.min.y + edge), t_vec2(text_min.x + text_width + cursor_width, frame.max.y - edge));
        const bool overflows = area || state.scroll > 0.f || (state.lines[0].shaped ? editor.line_width(*shown, state.lines[0]) : font.width(*shown, 0, smaller((int)shown->size(), 4096))) > text_width;
        if (overflows)
            drawlist->push_clip(clip.min, clip.max, true);
        const t_rect view(drawlist->clip().min, drawlist->clip().max);
        const int first = clamp((int)floorf((view.min.y - text_min.y) / line_height), 0, (int)state.lines.size());
        const int last = clamp((int)ceilf((view.max.y - text_min.y) / line_height), first, (int)state.lines.size());
        const t_rgba color = look.text, dimmed = look.selection;
        const int selection_from = editor.from(), selection_to = editor.to();
        const bool shows_selection = (editing || in_menu) && state.composition.empty() && selection_from != selection_to;
        for (int n = first; n < last; n++) {
            const t_line& line = state.lines[n];
            const float y = text_min.y + n * line_height;
            int begin = line.begin, end = line.end;
            float x = text_min.x - state.scroll + editor.line_left(*shown, line);
            if (!area && !line.shaped) { // only the characters that show, it can be much longer than the box
                while (begin < line.end && x < clip.min.x) {
                    const int next = options.password ? next_character(*shown, begin) : right_of(*shown, begin);
                    const float w = font.width(*shown, begin, next);
                    if (x + w >= clip.min.x)
                        break;
                    x += w;
                    begin = next;
                }
                end = begin;
                for (float right = x; end < line.end && right < clip.max.x; ) {
                    const int next = options.password ? next_character(*shown, end) : right_of(*shown, end);
                    right += font.width(*shown, end, next);
                    end = next;
                }
            }
            if (shows_selection && selection_from <= line.end && selection_to >= line.begin && selection_to > line.begin - (selection_from < line.begin)) {
                const float left = text_min.x - state.scroll, more = selection_to > line.end ? whole(line_height * 0.25f) : 0.f; // on to the next line
                const auto rect = [&](float from, float to) {
                    if (to > from)
                        drawlist->fill_rect(t_vec2(whole(left + from), y), t_vec2(whole(left + to), y + line_height), dimmed);
                };
                if (line.shaped || line.back) {
                    editor.each_piece(*shown, line, selection_from, selection_to, rect);
                    const float end = line.shaped ? editor.x_of(*shown, line.end, n) : editor.line_left(*shown, line);
                    line.back ? rect(end - more, end) : rect(end, end + more);
                }
                else
                    rect(font.width(*shown, line.begin, larger(line.begin, selection_from)), font.width(*shown, line.begin, smaller(line.end, selection_to)) + more);
            }
            if (options.password) {
                for (int i = begin; i < end; i = next_character(*shown, i), x += font.dot)
                    drawlist->fill_circle(t_vec2(x + font.dot * 0.5f, y + line_height * 0.5f), line_height * 0.15f, color);
            }
            else if (line.shaped)
                resources::shaping::draw(drawlist, font.font, font.scale, t_vec2(x, y), color, t_vec4(view.min.x, view.min.y, view.max.x, view.max.y), layout_of(font.font, *shown, line), false);
            else if (end > begin)
                drawlist->text(t_vec2(x, y), color, shown->data() + begin, shown->data() + end);
            if (!state.composition.empty()) { // underlined
                const auto underline = [&](int from, int to, float thickness) {
                    const float left = text_min.x - state.scroll, bottom = y + line_height;
                    editor.each_piece(*shown, line, state.cursor + from, state.cursor + to, [&](float from, float to) {
                        drawlist->fill_rect(t_vec2(left + from, bottom - thickness), t_vec2(left + to, bottom), color);
                    });
                };
                const float thickness = larger(1.f, scale);
                underline(0, (int)state.composition.size(), thickness);
                int from, to;
                input::composition_marked(&from, &to);
                if (from > 0 || to < (int)state.composition.size()) // korean and chinese mark everything
                    underline(from, to, thickness * 2.f);
            }
        }
        if (shown->empty() && options.hint) { // where typing starts
            const char* const end = render::text::label_end(options.hint);
            const float wrap_width = area ? text_width : 0.f;
            float x = from_right ? whole(text_width - font.font->measure(options.hint, end, line_height, wrap_width).x) : 0.f;
            if (x < 0.f && !resources::shaping::goes_left({ options.hint, end }, true)) // its beginning shows
                x = 0.f;
            drawlist->text(text_min + t_vec2(x, 0.f), look.hint, options.hint, end, { .wrap_width = wrap_width, .clip = &clip });
        }

        if (editing && input::focused() && !options.read_only) {
            // it stops blinking once nothing was typed for a while, the window can rest then
            const double since = ui::time - state.moved;
            const bool blinks = look.blink > 0.f && since < 10.0;
            if (!blinks || (long long)(since / look.blink) % 2 == 0)
                drawlist->fill_rect(cursor_rect.min, cursor_rect.max, look.cursor);
            if (blinks)
                ui::animate_in(look.blink - (float)fmod(since, look.blink));
        }
        if (overflows)
            drawlist->pop_clip();
    }

    if (area) {
        core::set_cursor(t_vec2(padding.x, padding.y));
        core::layout(t_vec2(0.f, whole(state.lines.size() * line_height)));
        core::end_surface();
        core::last.on_it = surface;
    }
    if (editing)
        core::last.menu_at = core::from_window(menu_at);
    if (!core::disabled && menu::built_in(hash("##menu", id), "")) {
        widgets::text_items();
        menu::end();
    }
    if (left_now && (options.password || holds != holds_text)) // nothing of a password stays behind
        states.erase(id);
    if (editing && !options.password && state.cursor == state.anchor && !editor.result.submitted)
        editor.result.word = editor.word();
    return editor.result;
}

void celosia::widgets::type(t_id text_box, std::string_view text) { put_in(text_box, types, text); }

void celosia::widgets::complete(std::string_view with, bool space) {
    if (const t_id box = core::edited())
        put_in(box, completes, with, space);
}

void celosia::widgets::text_items() {
    const auto found = states.find(typed_last);
    const t_state* const state = found != states.end() && found->second.drawn >= core::frame() - 1 ? &found->second : nullptr;
    const bool writes = !state || !state->read_only, selected = state && state->cursor != state->anchor, copied = selected && !state->password;
    const auto item = [](const char* label, const char* keys, bool enabled, e_does does) {
        if (menu::item(label, shortcuts::written(shortcuts::read(keys)).c_str(), false, enabled))
            put_in(typed_last, does);
    };
    if (writes) {
        item(text_words.undo, "Ctrl+Z", state && state->undone < (int)state->edits.size(), undoes);
        item(text_words.redo, "Ctrl+Y", state && state->undone > 0, redoes);
        menu::separator();
        item(text_words.cut, "Ctrl+X", copied, cuts);
    }
    item(text_words.copy, "Ctrl+C", copied, copies);
    if (writes) {
        item(text_words.paste, "Ctrl+V", state != nullptr, pastes);
        item(text_words.remove, "Del", selected, erases);
    }
    menu::separator();
    item(text_words.select_all, "Ctrl+A", state && !state->text.empty(), selects_all);
}

widgets::t_text_result celosia::widgets::text_box(const char* label, std::string* text, const t_text_options& options) {
    return edit_text(label, text, 0, options, holds_text);
}

widgets::t_text_result celosia::widgets::text_area(const char* label, std::string* text, int lines, const t_text_options& options) {
    t_text_options in_lines = options;
    in_lines.password = false;
    if (lines <= 0)
        lines = (int)larger(smaller((core::available().y - style::frame::size_padding.y * 2.f) / core::font_size(), 10000.f), 0.f);
    return edit_text(label, text, larger(lines, 1), in_lines, holds_text);
}

static std::string formatted_given;
static std::string typing, showing, formatted; // only one is typed in at a time. formatted: what the value looks like, it only changes when typing is something else
static t_id typing_in = 0;
static int typing_frame = 0;

// a text box that holds the value as text while it's typed in. parse gives false when it isn't a number, the value stays then
template <typename T, typename P, typename F>
static bool number_box(const char* label, T* v, T min, T max, T step, bool (*allow)(unsigned int), const P& parse, const F& format) {
    if (typing_frame < core::frame() - 1) // it went away while it was typed in
        typing_in = 0;
    const t_id id = core::id(label);
    const bool before = typing_in == id;
    if (!before) {
        showing.clear();
        format(showing, *v);
    }
    const T old = *v;
    const auto show = [&] {
        typing.clear();
        format(typing, *v);
        formatted = typing;
    };
    const auto take = [&](T value) { *v = clamp(value, min, max); };
    const auto given = [&] {
        T value;
        if (typing != formatted && parse(typing, &value))
            take(value);
    };

    widgets::t_text_options options;
    options.allow = allow;
    if (core::measuring()) {
        edit_text(label, &showing, 0, options, holds_number);
        return false;
    }
    const bool takes_keys = core::editing(id), editing = takes_keys || (before && core::popup_open(hash("##menu", id))); // its menu is about what's being typed
    if (editing && !before) {
        typing_in = id;
        show();
    }
    bool reverted = false, stepped = false;
    if (takes_keys && input::focused())
        for (const input::t_typed& typed : input::typed()) {
            reverted |= typed.key == keys::escape;
            const int by = typed.key == keys::up ? 1 : typed.key == keys::down ? -1 : typed.key == keys::page_up ? 10 : typed.key == keys::page_down ? -10 : 0;
            if (by == 0)
                continue;
            given();
            const double to = (double)*v + (double)step * by * (typed.shift ? 10 : 1); // doesn't overflow
            *v = to <= (double)min ? min : to >= (double)max ? max : (T)to;
            show();
            stepped = true;
        }
    if (reverted)
        show();
    double given_value = 0.0;
    bool is_given = accessibility::given_number(id, &given_value);
    if (T parsed; accessibility::given_text(id, &formatted_given) && parse(formatted_given, &parsed)) {
        given_value = (double)parsed;
        is_given = true;
    }
    if (is_given) {
        *v = given_value <= (double)min ? min : given_value >= (double)max ? max : (T)given_value;
        if (typing_in == id)
            show();
        else {
            showing.clear();
            format(showing, *v);
        }
    }
    const widgets::t_text_result result = edit_text(label, typing_in == id ? &typing : &showing, 0, options, stepped ? holds_new_number : holds_number);
    if (accessibility::active)
        accessibility::number((float)*v, (float)min, (float)max, (float)step);
    if (typing_in == id && (result.submitted || !editing)) {
        given();
        show();
        if (!editing)
            typing_in = 0;
    }
    if (typing_in == id)
        typing_frame = core::frame();
    return *v != old;
}

bool celosia::widgets::number(const char* label, float* v, float min, float max, float step, const char* format) {
    return number_box(label, v, min, max, step,
        [](unsigned int c) { return (c >= '0' && c <= '9') || c == '.' || c == ',' || c == '-' || c == '+' || c == 'e' || c == 'E'; },
        [](const std::string& text, float* out) {
            std::string dots = text;
            for (char& c : dots)
                if (c == ',') // the decimal point on many keyboards
                    c = '.';
            const char* begin = dots.c_str() + (dots[0] == '+');
            const auto [end, error] = std::from_chars(begin, dots.c_str() + dots.size(), *out);
            return error == std::errc() && end == dots.c_str() + dots.size() && std::isfinite(*out);
        },
        [format](std::string& out, float value) {
            char text[64];
            snprintf(text, count(text), format, value);
            out = text;
        });
}

bool celosia::widgets::number(const char* label, int* v, int min, int max, int step) {
    return number_box(label, v, min, max, step,
        [](unsigned int c) { return (c >= '0' && c <= '9') || c == '-' || c == '+'; },
        [](const std::string& text, int* out) {
            const char* begin = text.c_str() + (text[0] == '+');
            const auto [end, error] = std::from_chars(begin, text.c_str() + text.size(), *out);
            return error == std::errc() && end == text.c_str() + text.size();
        },
        [](std::string& out, int value) { out = std::to_string(value); });
}

static const celosia::ui::t_kept kept(states, to_put_in, typed_last, checked, formatted_given, typing, showing, formatted, typing_in, typing_frame);
