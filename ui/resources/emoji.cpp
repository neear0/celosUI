#include "../ui.h"
#include "emoji.h"

using namespace celosia::resources;

static bool flag_half(unsigned int c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }
static bool skin_tone(unsigned int c) { return c >= 0x1F3FB && c <= 0x1F3FF; }
static bool picture(unsigned int c) { return (c >= 0x1F000 && c < 0x20000) || (c >= 0x2190 && c < 0x3300) || c == 0x203C || c == 0x2049 || c == 0x2122 || c == 0x2139 || c == 0xA9 || c == 0xAE; }

bool emoji::may_start(unsigned int c) { return picture(c); }

bool emoji::in_color(unsigned int c) {
    if (c >= 0x1F000)
        return c < 0x20000 && !(c >= 0x1F100 && c < 0x1F18E) && !(c >= 0x1F1AD && c < 0x1F1E6) && !(c >= 0x1F780 && c < 0x1F7E0) && !(c >= 0x1F800 && c < 0x1F90C); // letters in circles and shapes
    static constexpr struct { unsigned short first, last; } always[] = {
        { 0x231A, 0x231B }, { 0x23E9, 0x23EC }, { 0x23F0, 0x23F0 }, { 0x23F3, 0x23F3 }, { 0x25FD, 0x25FE }, { 0x2614, 0x2615 }, { 0x2648, 0x2653 }, { 0x267F, 0x267F },
        { 0x2693, 0x2693 }, { 0x26A1, 0x26A1 }, { 0x26AA, 0x26AB }, { 0x26BD, 0x26BE }, { 0x26C4, 0x26C5 }, { 0x26CE, 0x26CE }, { 0x26D4, 0x26D4 }, { 0x26EA, 0x26EA },
        { 0x26F2, 0x26F3 }, { 0x26F5, 0x26F5 }, { 0x26FA, 0x26FA }, { 0x26FD, 0x26FD }, { 0x2705, 0x2705 }, { 0x270A, 0x270B }, { 0x2728, 0x2728 }, { 0x274C, 0x274C },
        { 0x274E, 0x274E }, { 0x2753, 0x2755 }, { 0x2757, 0x2757 }, { 0x2795, 0x2797 }, { 0x27B0, 0x27B0 }, { 0x27BF, 0x27BF }, { 0x2B1B, 0x2B1C }, { 0x2B50, 0x2B50 }, { 0x2B55, 0x2B55 },
    };
    for (const auto& range : always)
        if (c >= range.first && c <= range.last)
            return true;
    return false;
}

const char* emoji::sequence(const char* text, const char* end, unsigned int (&codes)[longest], int* count) {
    int n = 0;
    const char* at = text;
    const auto take = [&](const auto& wanted) { // the next one, if it is that
        unsigned int c = 0;
        if (at >= end || n == longest)
            return false;
        const int length = ImTextCharFromUtf8(&c, at, end);
        if (!wanted(c))
            return false;
        codes[n++] = c;
        at += length;
        return true;
    };
    const auto is = [&](unsigned int wanted) { return take([wanted](unsigned int c) { return c == wanted; }); };

    *count = 0;
    if (take([](unsigned int c) { return (c >= '0' && c <= '9') || c == '#' || c == '*'; })) {
        is(0xFE0F);
        if (!is(0x20E3))
            return text;
    }
    else if (take(flag_half)) {
        if (!take(flag_half))
            return text;
    }
    else {
        do {
            if (!take(picture))
                return text;
            is(0xFE0F);
            take(skin_tone);
            while (take([](unsigned int c) { return c >= 0xE0020 && c <= 0xE007F; })) // the flags of England, Scotland and Wales
                ;
        } while (is(0x200D));
    }
    *count = n;
    return n > 1 ? at : text;
}

std::string_view emoji::utf8(unsigned int c, char (&out)[4]) {
    const int length = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    for (int i = length - 1; i > 0; i--, c >>= 6)
        out[i] = (char)(0x80 | (c & 0x3F));
    out[0] = (char)(length == 1 ? c : (0xF00 >> length & 0xFF) | c);
    return { out, (size_t)length };
}

int emoji::t_joined::covered(size_t coverage, unsigned int glyph) const {
    const unsigned int format = u16(coverage), count = u16(coverage + 2);
    for (unsigned int low = 0, high = count; low < high; ) { // sorted
        const unsigned int middle = (low + high) / 2;
        const size_t entry = coverage + 4 + (size_t)middle * (format == 1 ? 2 : 6);
        const unsigned int first = u16(entry), last = format == 1 ? first : u16(entry + 2);
        if (glyph < first)
            high = middle;
        else if (glyph > last)
            low = middle + 1;
        else
            return format == 1 ? (int)middle : (int)(u16(entry + 4) + glyph - first);
    }
    return -1;
}

unsigned int emoji::t_joined::find(const unsigned int* glyphs, int count) const {
    const size_t lookups = u16(8); // in the order they're in, whatever language they're for
    for (unsigned int i = 0; lookups && i < u16(lookups); i++) {
        const size_t lookup = lookups + u16(lookups + 2 + i * 2);
        for (unsigned int k = 0; k < u16(lookup + 4); k++) {
            unsigned int type = u16(lookup);
            size_t part = lookup + u16(lookup + 6 + k * 2);
            if (type == 7) { // it's further away
                type = u16(part + 2);
                part += u32(part + 4);
            }
            if (type != 4)
                continue;
            const int set_index = covered(part + u16(part + 2), glyphs[0]);
            if (set_index < 0 || set_index >= (int)u16(part + 4))
                continue;
            const size_t set = part + u16(part + 6 + (size_t)set_index * 2);
            for (unsigned int l = 0; l < u16(set); l++) {
                const size_t ligature = set + u16(set + 2 + l * 2);
                bool same = (int)u16(ligature + 2) == count;
                for (int n = 1; n < count && same; n++)
                    same = u16(ligature + 4 + (size_t)(n - 1) * 2) == glyphs[n];
                if (same)
                    return u16(ligature);
            }
        }
    }
    return 0;
}
