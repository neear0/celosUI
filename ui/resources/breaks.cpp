#include "../ui.h"
#include "breaks.h"
#include <algorithm>

using namespace celosia::resources;

// what a character does to a line, the classes of uax #14. ones that hardly show up in a ui count as letters
namespace {
    enum e_kind : unsigned char {
        letter, hebrew, digit, ideograph, blank,
        opening, closing, closing_round,     // brackets. a letter sticks to a round one before it: f(x)s
        quote, quote_opens, quote_closes,
        exclamation, comma, slash,
        hyphen, dash,                        // dash: the ones that aren't a minus too
        after, before, both,                 // a line can break after it, before it or on both sides
        inside,                              // never the first one of a line, like small kana
        dots, prefix, postfix, flag,
        glue, no_break, zero_space, joiner,
        mark,                                // goes with what's before it
        even_opens, odd_opens, odd_inside,   // of a range: the even ones are opening, the others closing. or the other way around, or every other one is a small kana
        none = letter
    };
    constexpr unsigned char wide = 0x40, joined = 0x80; // chinese, japanese and korean, and with a zero width joiner after it

    struct t_range { unsigned int first, last; unsigned char kind; };
    constexpr auto ranges = [] {
        auto all = std::to_array<t_range>({
            { '\t', '\t', blank }, { ' ', ' ', blank }, { 0x200B, 0x200B, zero_space }, { 0x200D, 0x200D, joiner }, { 0x2060, 0x2060, no_break }, { 0xFEFF, 0xFEFF, no_break },
            { 0xA0, 0xA0, glue }, { 0xF08, 0xF08, glue }, { 0xF0C, 0xF0C, glue }, { 0xF12, 0xF12, glue }, { 0x2007, 0x2007, glue }, { 0x2011, 0x2011, glue }, { 0x202F, 0x202F, glue },
            { '\r', '\r', mark }, { 0x300, 0x36F, mark }, { 0x1160, 0x11FF, mark }, { 0x20D0, 0x20FF, mark }, { 0x302A, 0x302F, mark }, { 0x3099, 0x309A, mark }, { 0xD7B0, 0xD7FF, mark },
            { 0xFE00, 0xFE0F, mark }, { 0xFE20, 0xFE2F, mark }, { 0x1F3FB, 0x1F3FF, mark }, { 0xE0000, 0xE01EF, mark },

            { '(', '(', opening }, { '[', '[', opening }, { '{', '{', opening }, { 0xA1, 0xA1, opening }, { 0xBF, 0xBF, opening }, { 0xF3A, 0xF3D, even_opens }, { 0x201A, 0x201A, opening },
            { 0x201E, 0x201E, opening }, { 0x2045, 0x2046, odd_opens }, { 0x207D, 0x207E, odd_opens }, { 0x208D, 0x208E, odd_opens }, { 0x2308, 0x230B, even_opens }, { 0x2329, 0x232A, odd_opens | wide },
            { 0x2768, 0x2775, even_opens }, { 0x27C5, 0x27C6, odd_opens }, { 0x27E6, 0x27EF, even_opens }, { 0x2983, 0x2998, odd_opens }, { 0x29D8, 0x29DB, even_opens }, { 0x29FC, 0x29FD, even_opens },
            { 0x2E22, 0x2E29, even_opens }, { 0x3008, 0x3011, even_opens | wide }, { 0x3014, 0x301B, even_opens | wide }, { 0x301D, 0x301D, opening | wide }, { 0xFD3F, 0xFD3F, opening },
            { 0xFE17, 0xFE18, odd_opens | wide }, { 0xFE35, 0xFE44, odd_opens | wide }, { 0xFE47, 0xFE48, odd_opens | wide }, { 0xFE59, 0xFE5E, odd_opens | wide },
            { 0xFF08, 0xFF08, opening | wide }, { 0xFF3B, 0xFF3B, opening | wide }, { 0xFF5B, 0xFF5B, opening | wide }, { 0xFF5F, 0xFF60, odd_opens | wide }, { 0xFF62, 0xFF63, even_opens | wide },
            { ')', ')', closing_round }, { ']', ']', closing_round }, { '}', '}', closing }, { 0x3001, 0x3002, closing | wide }, { 0x301E, 0x301F, closing | wide }, { 0xFD3E, 0xFD3E, closing },
            { 0xFE10, 0xFE12, closing | wide }, { 0xFE50, 0xFE52, closing | wide }, { 0xFF09, 0xFF09, closing | wide }, { 0xFF0C, 0xFF0C, closing | wide }, { 0xFF0E, 0xFF0E, closing | wide },
            { 0xFF3D, 0xFF3D, closing | wide }, { 0xFF5D, 0xFF5D, closing | wide }, { 0xFF61, 0xFF61, closing | wide }, { 0xFF64, 0xFF64, closing | wide },

            { '"', '"', quote }, { '\'', '\'', quote }, { 0x275B, 0x2760, quote }, { 0xAB, 0xAB, quote_opens }, { 0x2018, 0x2018, quote_opens }, { 0x201B, 0x201C, quote_opens },
            { 0x201F, 0x201F, quote_opens }, { 0x2039, 0x2039, quote_opens }, { 0xBB, 0xBB, quote_closes }, { 0x2019, 0x2019, quote_closes }, { 0x201D, 0x201D, quote_closes }, { 0x203A, 0x203A, quote_closes },
            { '!', '!', exclamation }, { '?', '?', exclamation }, { 0x5C6, 0x5C6, exclamation }, { 0x61B, 0x61B, exclamation }, { 0x61D, 0x61F, exclamation }, { 0x6D4, 0x6D4, exclamation },
            { 0xF0D, 0xF11, exclamation }, { 0xF14, 0xF14, exclamation }, { 0x2762, 0x2763, exclamation }, { 0xFE15, 0xFE16, exclamation | wide }, { 0xFE56, 0xFE57, exclamation | wide },
            { 0xFF01, 0xFF01, exclamation | wide }, { 0xFF1F, 0xFF1F, exclamation | wide },
            { ',', ',', comma }, { '.', '.', comma }, { ':', ';', comma }, { 0xB7, 0xB7, comma }, { 0x37E, 0x37E, comma }, { 0x387, 0x387, comma }, { 0x589, 0x589, comma }, { 0x60C, 0x60D, comma },
            { 0x2044, 0x2044, comma }, { '/', '/', slash }, { '\\', '\\', slash }, // unicode has the backslash go with a number after it because it's a yen sign in old japanese fonts, here it's in paths
            { '-', '-', hyphen }, { 0xAD, 0xAD, dash }, { 0x58A, 0x58A, dash }, { 0x5BE, 0x5BE, dash }, { 0x2010, 0x2010, dash },

            { '|', '|', after }, { 0x964, 0x965, after }, { 0xE5A, 0xE5B, after }, { 0xF0B, 0xF0B, after }, { 0xF34, 0xF34, after }, { 0xF7F, 0xF7F, after }, { 0xF85, 0xF85, after },
            { 0xFBE, 0xFBF, after }, { 0xFD2, 0xFD2, after }, { 0x104A, 0x104B, after }, { 0x1361, 0x1361, after }, { 0x17D4, 0x17D5, after }, { 0x17D8, 0x17D8, after }, { 0x17DA, 0x17DA, after },
            { 0x2000, 0x2006, after }, { 0x2008, 0x200A, after }, { 0x2012, 0x2013, after }, { 0x2027, 0x2027, after }, { 0x2056, 0x2056, after }, { 0x2058, 0x205B, after }, { 0x205D, 0x205F, after },
            { 0x3000, 0x3000, after | wide }, { 0xB4, 0xB4, before }, { 0x2C8, 0x2C8, before }, { 0x2CC, 0x2CC, before }, { 0x2DF, 0x2DF, before }, { 0xF01, 0xF04, before }, { 0xF06, 0xF07, before },
            { 0xF09, 0xF0A, before }, { 0x2014, 0x2014, both }, { 0x2E3A, 0x2E3B, both },
            { 0x17D6, 0x17D6, inside }, { 0x203C, 0x203D, inside }, { 0x2047, 0x2049, inside }, { 0x3005, 0x3005, inside | wide }, { 0x301C, 0x301C, inside | wide }, { 0x303B, 0x303C, inside | wide },
            { 0x3041, 0x304A, odd_inside | wide }, { 0x3063, 0x3063, inside | wide }, { 0x3083, 0x3088, odd_inside | wide }, { 0x308E, 0x308E, inside | wide }, { 0x3095, 0x3096, inside | wide },
            { 0x309B, 0x309E, inside | wide }, { 0x30A0, 0x30A0, inside | wide }, { 0x30A1, 0x30AA, odd_inside | wide }, { 0x30C3, 0x30C3, inside | wide }, { 0x30E3, 0x30E8, odd_inside | wide },
            { 0x30EE, 0x30EE, inside | wide }, { 0x30F5, 0x30F6, inside | wide }, { 0x30FB, 0x30FE, inside | wide }, { 0x31F0, 0x31FF, inside | wide }, { 0xA015, 0xA015, inside | wide },
            { 0xFE13, 0xFE14, inside | wide }, { 0xFE54, 0xFE55, inside | wide }, { 0xFF1A, 0xFF1B, inside | wide }, { 0xFF65, 0xFF65, inside | wide }, { 0xFF67, 0xFF70, inside | wide },
            { 0xFF9E, 0xFF9F, inside | wide }, { 0x2024, 0x2026, dots }, { 0x22EF, 0x22EF, dots }, { 0xFE19, 0xFE19, dots | wide },

            { '0', '9', digit }, { 0x660, 0x669, digit }, { 0x66B, 0x66C, digit }, { 0x6F0, 0x6F9, digit }, { 0x966, 0x96F, digit }, { 0x9E6, 0x9EF, digit }, { 0xA66, 0xA6F, digit },
            { 0xAE6, 0xAEF, digit }, { 0xB66, 0xB6F, digit }, { 0xBE6, 0xBEF, digit }, { 0xC66, 0xC6F, digit }, { 0xCE6, 0xCEF, digit }, { 0xD66, 0xD6F, digit }, { 0xDE6, 0xDEF, digit },
            { 0xE50, 0xE59, digit }, { 0xED0, 0xED9, digit }, { 0xF20, 0xF29, digit }, { 0x1040, 0x1049, digit }, { 0x1090, 0x1099, digit }, { 0x17E0, 0x17E9, digit },
            { '$', '$', prefix }, { '+', '+', prefix }, { 0xA3, 0xA5, prefix }, { 0xB1, 0xB1, prefix }, { 0x58F, 0x58F, prefix }, { 0x9FB, 0x9FB, prefix }, { 0xAF1, 0xAF1, prefix }, { 0xBF9, 0xBF9, prefix },
            { 0xE3F, 0xE3F, prefix }, { 0x17DB, 0x17DB, prefix }, { 0x20A0, 0x20A6, prefix }, { 0x20A8, 0x20A8, prefix }, { 0x20A9, 0x20A9, prefix | wide }, { 0x20AA, 0x20B5, prefix },
            { 0x20B7, 0x20BA, prefix }, { 0x20BC, 0x20BD, prefix }, { 0x20BF, 0x20BF, prefix }, { 0x20C1, 0x20CF, prefix }, { 0x2116, 0x2116, prefix }, { 0x2212, 0x2213, prefix },
            { 0xFE69, 0xFE69, prefix | wide }, { 0xFF04, 0xFF04, prefix | wide }, { 0xFFE1, 0xFFE1, prefix | wide }, { 0xFFE5, 0xFFE6, prefix | wide },
            { '%', '%', postfix }, { 0xA2, 0xA2, postfix }, { 0xB0, 0xB0, postfix }, { 0x609, 0x60B, postfix }, { 0x66A, 0x66A, postfix }, { 0x9F2, 0x9F3, postfix }, { 0x9F9, 0x9F9, postfix },
            { 0xD79, 0xD79, postfix }, { 0x2030, 0x2037, postfix }, { 0x2057, 0x2057, postfix }, { 0x20A7, 0x20A7, postfix }, { 0x20B6, 0x20B6, postfix }, { 0x20BB, 0x20BB, postfix },
            { 0x20BE, 0x20BE, postfix }, { 0x20C0, 0x20C0, postfix }, { 0x2103, 0x2103, postfix }, { 0x2109, 0x2109, postfix }, { 0xFDFC, 0xFDFC, postfix }, { 0xFE6A, 0xFE6A, postfix | wide },
            { 0xFF05, 0xFF05, postfix | wide }, { 0xFFE0, 0xFFE0, postfix | wide },

            { 0x5D0, 0x5F2, hebrew }, { 0xFB1D, 0xFB4F, hebrew }, { 0x1F1E6, 0x1F1FF, flag },
            // emoji among the signs. the ones of their own blocks don't have to be here, nor do chinese characters: kind_of() has them
            { 0x231A, 0x231B, ideograph | wide }, { 0x23F0, 0x23F3, ideograph | wide }, { 0x2600, 0x2603, ideograph | wide }, { 0x2614, 0x2615, ideograph | wide }, { 0x2618, 0x2618, ideograph | wide },
            { 0x261A, 0x261F, ideograph | wide }, { 0x2639, 0x263B, ideograph | wide }, { 0x2668, 0x2668, ideograph | wide }, { 0x267F, 0x267F, ideograph | wide }, { 0x26BD, 0x26C8, ideograph | wide },
            { 0x26CD, 0x26CD, ideograph | wide }, { 0x26CF, 0x26D1, ideograph | wide }, { 0x26D3, 0x26D4, ideograph | wide }, { 0x26D8, 0x26D9, ideograph | wide }, { 0x26DC, 0x26DC, ideograph | wide },
            { 0x26DF, 0x26E1, ideograph | wide }, { 0x26EA, 0x26EA, ideograph | wide }, { 0x26F1, 0x26F5, ideograph | wide }, { 0x26F7, 0x26FA, ideograph | wide }, { 0x26FD, 0x2704, ideograph | wide },
            { 0x2708, 0x270D, ideograph | wide }, { 0x2764, 0x2764, ideograph | wide },
        });
        std::sort(all.begin(), all.end(), [](const t_range& a, const t_range& b) { return a.first < b.first; });
        return all;
    }();

    constexpr unsigned char look_up(unsigned int c) {
        const auto after = std::upper_bound(ranges.begin(), ranges.end(), c, [](unsigned int c, const t_range& range) { return c < range.first; });
        if (after != ranges.begin() && c <= (after - 1)->last) {
            const unsigned char kind = (after - 1)->kind, is_wide = kind & wide;
            switch (kind & ~wide) {
            case even_opens: return (c & 1 ? closing : opening) | is_wide;
            case odd_opens: return (c & 1 ? opening : closing) | is_wide;
            case odd_inside: return (c & 1 ? inside : ideograph) | is_wide;
            default: return kind;
            }
        }
        const auto in = [c](unsigned int first, unsigned int last) { return c >= first && c <= last; };
        return in(0x1100, 0x115F) || in(0x2E80, 0xA4CF) || in(0xAC00, 0xD7AF) || in(0xF900, 0xFAFF) || in(0xFE30, 0xFE6F) || in(0xFF01, 0xFFEF) || in(0x1F000, 0x1FAFF) || in(0x20000, 0x3FFFD)
            ? ideograph | wide : letter;
    }
    constexpr auto ascii = [] {
        std::array<unsigned char, 128> all = {};
        for (unsigned int c = 0; c < all.size(); c++)
            all[c] = look_up(c);
        return all;
    }();

    struct t_char {
        int at; // in the text
        unsigned char kind;
    };
    std::vector<t_char> chars; // what's being looked at, without its marks
    constexpr e_kind nothing = mark; // before the first and after the last one
    e_kind kind(int i) { return i >= 0 && i < (int)chars.size() ? (e_kind)(chars[i].kind & 31) : nothing; }

    struct t_kinds { // a few of them at once
        unsigned int bits = 0;
        constexpr t_kinds(std::initializer_list<e_kind> kinds) { for (const e_kind kind : kinds) bits |= 1u << kind; }
        constexpr bool operator[](e_kind kind) const { return bits >> kind & 1; }
    };
    constexpr t_kinds letters = { letter, hebrew }, quotes = { quote, quote_opens, quote_closes }, hyphens = { hyphen, dash }, fixes = { prefix, postfix }, closed = { closing, closing_round };
}

static void read(std::string_view text, int from, int to) {
    chars.clear();
    for (int at = from; at < to; ) {
        unsigned int c = (unsigned char)text[at];
        if (c == '\n')
            break;
        const int length = c < 0x80 ? 1 : ImTextCharFromUtf8(&c, text.data() + at, text.data() + text.size());
        unsigned char kind = c < 0x80 ? ascii[c] : look_up(c);
        if (kind == mark || kind == joiner) {
            if (chars.empty() || chars.back().kind == blank || chars.back().kind == zero_space)
                chars.push_back({ at, letter });
            if (kind == joiner)
                chars.back().kind |= joined;
            else
                chars.back().kind &= ~joined;
        }
        else
            chars.push_back({ at, kind });
        at += length;
    }
}

static bool can_break(int i) { // between the one at i and the one before it. the numbers are the ones of the rules
    constexpr t_kinds starts = { nothing, blank, zero_space, glue }; // a word comes after it
    const auto is_wide = [](int n) { return n >= 0 && n < (int)chars.size() && (chars[n].kind & wide) != 0; };
    const auto number = [&](int n) { // it ends at n, like 1,000.5
        while (kind(n) == comma || kind(n) == slash)
            n--;
        return kind(n) == digit;
    };
    const e_kind last = kind(i - 1), next = kind(i), following = kind(i + 1);
    int word = i - 1; // the last one that isn't a space
    while (kind(word) == blank)
        word--;
    const e_kind before_spaces = kind(word);
    const bool spaced = word < i - 1;

    if (next == blank || next == zero_space) // 7
        return false;
    if (before_spaces == zero_space) // 8
        return true;
    if (chars[i - 1].kind & joined || next == no_break || last == no_break || last == glue) // 8a, 11, 12
        return false;
    if (next == glue && !spaced && !hyphens[last] && (last != after || starts[kind(i - 2)])) // 12a
        return false;
    if (closed[next] || next == exclamation || next == slash || before_spaces == opening) // 13, 14
        return false;
    if (before_spaces == quote_opens && (quotes[kind(word - 1)] || starts[kind(word - 1)] || kind(word - 1) == opening)) // 15a
        return false;
    if (next == quote_closes && (quotes[following] || closed[following] || t_kinds{ nothing, blank, glue, no_break, exclamation, comma, slash, zero_space }[following])) // 15b
        return false;
    if (next == comma) // 15c, 15d
        return spaced && following == digit;
    if ((next == inside && closed[before_spaces]) || (next == both && before_spaces == both)) // 16, 17
        return false;
    if (spaced) // 18
        return true;
    if ((quotes[next] && (next != quote_opens || !is_wide(i - 1) || !is_wide(i + 1))) || (quotes[last] && (last != quote_closes || !is_wide(i) || !is_wide(i - 2)))) // 19
        return false;
    if (hyphens[last] && letters[next]) { // 20a, for --all of them and "--in quotes" too
        int first = i - 2;
        while (hyphens[kind(first)])
            first--;
        if (starts[kind(first)] || quotes[kind(first)] || kind(first) == opening)
            return false;
    }
    if (hyphens[next] || t_kinds{ after, inside, dots }[next] || last == before || (hyphens[last] && kind(i - 2) == hebrew && next != hebrew) || (last == slash && next == hebrew)) // 21, 22
        return false;
    if ((letters[last] && next == digit) || (last == digit && letters[next]) || (last == prefix && next == ideograph) || (last == ideograph && next == postfix)) // 23
        return false;
    if ((fixes[last] && (letters[next] || fixes[next])) || (letters[last] && fixes[next])) // 24, and c++
        return false;
    if ((fixes[next] && (number(i - 1) || (closed[last] && number(i - 2)))) // 25
        || (fixes[last] && next == opening && (following == digit || (following == comma && kind(i + 2) == digit)))
        || (next == digit && (fixes[last] || last == hyphen || last == comma || number(i - 1))))
        return false;
    if ((letters[last] || last == comma) && letters[next]) // 28, 29
        return false;
    if ((next == opening && !is_wide(i) && (letters[last] || last == digit)) || (last == closing_round && (letters[next] || next == digit))) // 30
        return false;
    if (last == flag && next == flag) { // 30a, two are one
        int first = i - 1;
        while (kind(first - 1) == flag)
            first--;
        return (i - first) % 2 == 0;
    }
    if (last == slash || hyphens[last]) { // not one of the rules: n/a, e-mail and ./file stay whole, there have to be two characters on both sides
        constexpr t_kinds none = { nothing, blank, zero_space };
        return !none[kind(i - 2)] && !none[kind(i - 3)] && !none[following];
    }
    return true;
}

int breaks::last(std::string_view text, int line, int at) {
    // nearly always it's in a word of plain letters with a space before it, that doesn't take all of the rules
    constexpr t_kinds solid = { letter, digit, comma, quote }; // there's no break between these
    const auto plain = [&](int i) { return (unsigned char)text[i] < 0x80 ? (e_kind)ascii[(unsigned char)text[i]] : mark; };
    if (at < (int)text.size() && solid[plain(at)]) {
        int word = at;
        while (word > line && solid[plain(word - 1)])
            word--;
        if (word == line)
            return line;
        int before = word - 1;
        while (before >= line && plain(before) == blank)
            before--;
        const bool spaced = before < word - 1, letter_first = plain(word) == letter || plain(word) == digit;
        if (spaced && letter_first && (before < line || (plain(before) != opening && plain(before) != mark)))
            return word;
    }

    const int end = ImMin(at + 12, (int)text.size()); // it goes by what comes after it too
    for (int room = 24; ; room *= 4) { // and what comes before it, that's rarely much
        int from = ImMax(at - room, line);
        while (from > line && (text[from] & 0xC0) == 0x80)
            from--;
        read(text, from, end);
        for (int i = (int)chars.size() - 1; i > 0; i--) {
            if (chars[i].at > at)
                continue;
            constexpr t_kinds runs = { blank, comma, slash, hyphen, dash, flag }; // the rules look past as many of them as there are, and at two more
            int before = closed[kind(i - 1)] ? i - 2 : i - 1;
            while (runs[kind(before)])
                before--;
            if (before < 3 && from > line)
                break;
            if (can_break(i))
                return chars[i].at;
        }
        if (from == line)
            return line;
    }
}

void breaks::find(std::string_view paragraph, std::vector<unsigned char>& starts) {
    starts.assign(paragraph.size() + 1, 0);
    read(paragraph, 0, (int)paragraph.size());
    for (int i = 1; i < (int)chars.size(); i++)
        starts[chars[i].at] = can_break(i);
    find_words(paragraph, starts);
}
