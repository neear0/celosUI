#include "../ui.h"
#include "breaks.h"
#include <mutex>

// the words of thai, lao, khmer and burmese, which are written without spaces between them. a list of them says what's one, and of
// all ways to cut a text into words the one with the fewest is taken, what isn't in the list costs as much as a short word or more.
// it's right more often than icu, which looks three words ahead: 86, 96 and 87 of 100 breaks are where people put one in thai,
// khmer and burmese (icu's: 83, 92 and 82), and most others are inside of a compound, where a line may break as well

using namespace celosia::resources;

namespace {
    // the words themselves aren't in it, only 16 bits of a hash of each, spread over three places (a xor filter). so a list has 20
    // bits a word, 65 to 200 KB, and one of 65536 tries takes something for a word that isn't
    struct t_list {
        unsigned int first; // the 128 characters its words are written with
        int longest;
        unsigned int slots; // a third of them
        uint64_t seed;
        const unsigned char* bits;

        bool has(uint64_t hash) const {
            hash = (hash ^ hash >> 32) * 0xD6E8FEB86659FD93ull;
            hash ^= hash >> 32;
            const auto slot = [&](int n) {
                const unsigned char* at = bits + (((std::rotl(hash, 21 * n) & 0xFFFFFFFF) * slots >> 32) + (size_t)n * slots) * 2;
                return at[0] | at[1] << 8;
            };
            return (slot(0) ^ slot(1) ^ slot(2)) == (int)((hash ^ hash >> 32) & 0xFFFF);
        }
    };
    std::vector<t_list> lists;

    struct t_step { // the best way from a character to the end
        int cost, next;
        bool known; // it's a word up to next
    };
    std::vector<t_step> steps;
    std::vector<unsigned char> letters; // of the text, without the script
    std::vector<unsigned char> can_start;

    enum { thai = 0xE00, lao = 0xE80, burmese = 0x1000, khmer = 0x1780 };
    bool in(unsigned int c, unsigned int first, unsigned int last) { return c >= first && c <= last; }

    bool is_letter(unsigned int script, unsigned int c) { // the rest are digits and signs, words end there
        return script == burmese ? c < 0x40 || in(c, 0x4C, 0x7F) : script == khmer ? c < 0x54 || c == 0x57 || in(c, 0x5C, 0x5D) : in(c, 0x01, 0x3D) || in(c, 0x40, 0x4E) || in(c, 0x5C, 0x5F);
    }
    bool sticks(unsigned int script, unsigned int c) { // a vowel or sign that goes with what's before it
        return script == burmese ? in(c, 0x2B, 0x3E) || in(c, 0x56, 0x59) || in(c, 0x5E, 0x60) || in(c, 0x62, 0x64) || in(c, 0x67, 0x6D) || in(c, 0x71, 0x74)
            : script == khmer ? in(c, 0x34, 0x53) || c == 0x57 || c == 0x5D : in(c, 0x2F, 0x3D) || in(c, 0x45, 0x4E);
    }
}

static const t_list* list_of(unsigned int c) {
    for (const t_list& list : lists)
        if (c - list.first < 128)
            return is_letter(list.first, c - list.first) ? &list : nullptr;
    return nullptr;
}

static bool starts_word(unsigned int script, int i) { // it could, as far as the letters go
    const int count = (int)letters.size();
    const auto at = [&](int n) { return n < count ? letters[n] : 0; };
    const unsigned int c = at(i), before = letters[i - 1], next = at(i + 1);
    if (sticks(script, c))
        return false;
    if (script == khmer)
        return before != 0x52; // the next one goes below it
    if (script == burmese)
        return before != 0x39 && next != 0x3A && next != 0x39 && !(next == 0x37 && at(i + 2) == 0x3A); // the same, and a consonant without its vowel ends a syllable
    return !in(before, 0x40, 0x44) && next != 0x4C; // vowels that are written before their consonant, and letters that aren't said
}

static void cut(const t_list& list) { // letters, into steps
    const int count = (int)letters.size();
    can_start.assign(count + 1, 1);
    for (int i = 1; i < count; i++)
        can_start[i] = starts_word(list.first, i);
    steps.assign(count + 1, { INT_MAX, count, true });
    steps[count].cost = 0;
    for (int i = count - 1; i >= 0; i--) {
        if (!can_start[i])
            continue;
        t_step& step = steps[i];
        int after = i + 1;
        while (!can_start[after])
            after++;
        const t_step& rest = steps[after];
        step = { rest.cost + (rest.known ? 3 : 2), after, false }; // one syllable or letter that isn't part of a word
        uint64_t hash = list.seed;
        int parts = 0;
        for (int end = i + 1; end <= ImMin(count, i + list.longest); end++) {
            hash = (hash + letters[end - 1] + 1) * 0x9E3779B97F4A7C15ull;
            parts += can_start[end - 1];
            if (can_start[end] && list.has(hash))
                if (const int cost = steps[end].cost + (parts == 1 ? 3 : 2); cost <= step.cost)
                    step = { cost, end, true };
        }
    }
}

bool breaks::has_words(unsigned int c) { return c >= thai && c < khmer + 128 && list_of(c); }

void breaks::find_words(std::string_view text, std::vector<unsigned char>& starts) {
    if (lists.empty())
        return;
    static std::mutex one_at_a_time; // screen readers ask on another thread
    const std::lock_guard lock(one_at_a_time);
    for (size_t at = 0; at < text.size(); ) {
        const unsigned char first = (unsigned char)text[at];
        if (first != 0xE0 && first != 0xE1) { // neither of these scripts
            at++;
            continue;
        }
        unsigned int c;
        const char* const end = text.data() + text.size();
        const size_t begin = at;
        at += ImTextCharFromUtf8(&c, text.data() + at, end);
        const t_list* const list = list_of(c);
        if (!list)
            continue;
        letters.clear();
        do {
            letters.push_back((unsigned char)(c - list->first));
            at = begin + letters.size() * 3; // all of them are three bytes
            if (at < text.size())
                ImTextCharFromUtf8(&c, text.data() + at, end);
        } while (at < text.size() && list_of(c) == list);
        cut(*list);
        for (int i = steps[0].next, before = 0; i < (int)letters.size(); before = i, i = steps[i].next) {
            const bool one_letter = !steps[i].known && steps[i].next == i + 1 && steps[i + 1].known; // on its own it ends the word before it
            if ((steps[i].known || steps[before].known) && !one_letter)
                starts[begin + (size_t)i * 3] = 1;
        }
    }
}

void breaks::add_words(const unsigned char* list, int size) {
    t_list t;
    const auto read = [&](int at, int bytes) {
        uint64_t value = 0;
        for (int i = bytes - 1; i >= 0; i--)
            value = value << 8 | list[at + i];
        return value;
    };
    if (size < 16)
        return;
    t.first = (unsigned int)read(0, 2);
    t.longest = (int)read(2, 2);
    t.slots = (unsigned int)read(4, 4);
    t.seed = read(8, 8);
    t.bits = list + 16;
    if (t.slots > 0 && (uint64_t)t.slots * 6 + 16 <= (uint64_t)size)
        lists.push_back(t);
}
