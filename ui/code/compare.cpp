#include "compare.h"
#include "../basics.h"
#include <algorithm>
#include <array>
#include <cstring>

// every line gets a number, the same one when it's the same line. the ones that are only once in both texts belong together as long
// as they're in the same order, and what's between two of those is compared with the fewest changes there can be (myers' algorithm,
// "an o(nd) difference algorithm and its variations"). what was only put in or taken out often fits in several places, it goes
// where a person would say it does

using namespace celosia;
using namespace celosia::code;

namespace {
    enum e_character : unsigned char { sign, blank, letter };
    constexpr std::array<e_character, 256> characters = [] {
        std::array<e_character, 256> out{};
        for (int c = 0; c < 256; c++)
            out[c] = c == ' ' || c == '\t' || c == '\r' ? blank : (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c >= 0x80 ? letter : sign;
        return out;
    }();
    e_character kind_of(char c) { return characters[(unsigned char)c]; }

    struct t_numbers { // the same one for the same text
        struct t_slot { unsigned int hash; int number; };
        std::vector<t_slot> slots; // a power of two of them
        std::vector<std::string_view> texts; // by number

        void start(size_t most) {
            size_t size = 16;
            while (size < most * 2)
                size *= 2;
            slots.assign(size, { 0, -1 });
            texts.clear();
        }
        int of(std::string_view text) {
            constexpr unsigned long long mix = 0x9E3779B97F4A7C15u;
            unsigned long long hash = text.size() * mix, next = 0;
            size_t i = 0;
            for (; i + 8 <= text.size(); i += 8) {
                memcpy(&next, text.data() + i, 8);
                hash = (hash ^ next) * mix;
                hash ^= hash >> 32;
            }
            for (next = 0; i < text.size(); i++)
                next = next << 8 | (unsigned char)text[i];
            hash = (hash ^ next) * mix;
            const unsigned int high = (unsigned int)(hash >> 32);
            const size_t last = slots.size() - 1;
            for (i = high & last; slots[i].number >= 0; i = (i + 1) & last)
                if (slots[i].hash == high && texts[slots[i].number] == text)
                    return slots[i].number;
            slots[i] = { high, (int)texts.size() };
            texts.push_back(text);
            return slots[i].number;
        }
    };

    struct t_same { int before, after, count; }; // what's in both, from there on

    void add_to(std::vector<t_same>& same, int before, int after, int count) {
        if (count <= 0)
            return;
        if (!same.empty() && same.back().before + same.back().count == before && same.back().after + same.back().count == after)
            same.back().count += count;
        else
            same.push_back({ before, after, count });
    }

    // the fewest changes between two rows of numbers. it looks from both ends until the two meet, then does the same before and after
    // that place, so it takes no more room than the two are long
    struct t_fewest {
        const int* a;
        const int* b;
        std::vector<t_same>& same;
        int enough;                // changes it looks for, a place that's far enough is good enough after that
        std::vector<int> on, back; // how far it is on each diagonal, from the start and from the end

        void find(int a_from, int a_to, int b_from, int b_to) {
            int start = 0, end = 0;
            while (a_from + start < a_to && b_from + start < b_to && a[a_from + start] == b[b_from + start])
                start++;
            add_to(same, a_from, b_from, start);
            a_from += start, b_from += start;
            while (a_from < a_to - end && b_from < b_to - end && a[a_to - end - 1] == b[b_to - end - 1])
                end++;
            a_to -= end, b_to -= end;
            if (a_from < a_to && b_from < b_to) {
                const auto [x, y] = meet(a_from, a_to, b_from, b_to);
                find(a_from, x, b_from, y);
                find(x, a_to, y, b_to);
            }
            add_to(same, a_to, b_to, end);
        }

        std::pair<int, int> meet(int a_from, int a_to, int b_from, int b_to) { // a place the shortest way goes through
            const int n = a_to - a_from, m = b_to - b_from, difference = n - m;
            const bool odd = (difference & 1) != 0;
            const int most = smaller((n + m + 1) / 2, enough), middle = most + 1;
            if ((int)on.size() < 2 * most + 3)
                on.resize(2 * most + 3), back.resize(2 * most + 3);
            on[middle + 1] = back[middle + 1] = 0;
            // how far the next step gets on a diagonal. it's one more line of the first text or of the second one, then all that's the same
            const auto step = [&](std::vector<int>& reached, int d, int k, auto same_at) {
                int x = k == -d || (k != d && reached[middle + k - 1] < reached[middle + k + 1]) ? reached[middle + k + 1] : reached[middle + k - 1] + 1;
                while (x < n && x - k < m && same_at(x, x - k))
                    x++;
                return reached[middle + k] = x;
            };
            for (int d = 0; d <= most; d++) {
                // the diagonals that are outside of both have nothing on them
                const int first = -d + 2 * larger(0, d - m), last = d - 2 * larger(0, d - n);
                for (int k = first; k <= last; k += 2) {
                    const int x = step(on, d, k, [&](int x, int y) { return a[a_from + x] == b[b_from + y]; }), other = difference - k;
                    if (odd && other >= 1 - d && other <= d - 1 && x + back[middle + other] >= n)
                        return { a_from + x, b_from + x - k };
                }
                for (int k = first; k <= last; k += 2) {
                    const int x = step(back, d, k, [&](int x, int y) { return a[a_to - x - 1] == b[b_to - y - 1]; }), other = difference - k;
                    if (!odd && other >= -d && other <= d && x + on[middle + other] >= n)
                        return { a_to - x, b_to - x + k };
                }
            }
            int best = -1; // the furthest one from either end
            std::pair<int, int> at(a_to, b_to);
            for (int k = -most + 2 * larger(0, most - m); k <= most - 2 * larger(0, most - n); k += 2)
                for (const bool ends : { false, true }) {
                    const int x = smaller((ends ? back : on)[middle + k], n), y = x - k;
                    if (y >= 0 && y <= m && x + y > best)
                        best = x + y, at = ends ? std::pair(a_to - x, b_to - y) : std::pair(a_from + x, b_from + y);
                }
            return at;
        }
    };

    std::string_view line_of(std::string_view text, const std::vector<int>& begins, int i) { // without what ends it
        std::string_view out = text.substr(begins[i], begins[i + 1] - begins[i]);
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
            out.remove_suffix(1);
        return out;
    }

    struct t_comparison {
        std::string_view texts[2];
        const std::vector<int>* begins[2]; // of the lines
        std::vector<t_same> same;
        t_numbers all;
        std::vector<int> numbers[2];       // of each line
        std::vector<unsigned char> says;   // by number, that there are letters in it. an empty line or a bracket alone is in every text
        std::vector<int> times[2], place;  // by number, how often it's in the part that's looked at and where in the second text
        std::vector<int> kept[2], kept_at[2];
        std::vector<t_same> found;
        t_fewest fewest{ nullptr, nullptr, found, 100, {}, {} };

        t_comparison(std::string_view before, std::string_view after, const t_compared& to) : texts{ before, after }, begins{ &to.before, &to.after } {}

        int lines(int side) const { return (int)begins[side]->size() - 1; }
        std::string_view line(int side, int i) const { return line_of(texts[side], *begins[side], i); }

        void number(int from, int until_before, int until_after) {
            const int until[] = { until_before, until_after };
            all.start(until[0] - from + until[1] - from);
            for (int side = 0; side < 2; side++) {
                numbers[side].assign(lines(side), -1);
                for (int i = from; i < until[side]; i++) {
                    const std::string_view text = line(side, i);
                    const int number = numbers[side][i] = all.of(text);
                    if (number == (int)says.size()) {
                        int letters = 0;
                        for (size_t c = 0; c < text.size() && letters < 2; c++)
                            letters += kind_of(text[c]) == letter && text[c] != '_';
                        says.push_back(letters == 2);
                    }
                }
            }
            for (std::vector<int>* of : { &times[0], &times[1], &place })
                of->assign(says.size(), 0);
        }

        void look(int a, int a_to, int b, int b_to, int depth = 0) {
            int start = 0, end = 0;
            while (a + start < a_to && b + start < b_to && numbers[0][a + start] == numbers[1][b + start])
                start++;
            add_to(same, a, b, start);
            a += start, b += start;
            while (a < a_to - end && b < b_to - end && numbers[0][a_to - end - 1] == numbers[1][b_to - end - 1])
                end++;
            a_to -= end, b_to -= end;
            if (a < a_to && b < b_to) {
                const std::vector<t_same> row = depth < 40 ? only_once(a, a_to, b, b_to) : std::vector<t_same>();
                if (row.empty())
                    look_closely(a, a_to, b, b_to);
                else {
                    for (const t_same& one : row) {
                        look(a, one.before, b, one.after, depth + 1);
                        add_to(same, one.before, one.after, 1);
                        a = one.before + 1, b = one.after + 1;
                    }
                    look(a, a_to, b, b_to, depth + 1);
                }
            }
            add_to(same, a_to, b_to, end);
        }

        // the lines that are only once in both, as many as there are in the same order. the count of each is how many lines around it are
        // the same too, those count for which ones it takes
        std::vector<t_same> only_once(int a, int a_to, int b, int b_to) {
            std::vector<t_same> out;
            for (int i = a; i < a_to; i++)
                times[0][numbers[0][i]]++;
            for (int i = b; i < b_to; i++)
                times[1][numbers[1][i]]++, place[numbers[1][i]] = i;
            for (int i = a; i < a_to; i++)
                if (const int number = numbers[0][i]; says[number] && times[0][number] == 1 && times[1][number] == 1)
                    out.push_back({ i, place[number], 1 });
            forget(a, a_to, b, b_to);
            if (out.size() <= 1)
                return out;

            for (size_t i = 0; i < out.size(); i++) {
                const int at_a = out[i].before, at_b = out[i].after;
                if (i > 0 && at_a - out[i - 1].before == at_b - out[i - 1].after && std::equal(numbers[0].begin() + out[i - 1].before, numbers[0].begin() + at_a, numbers[1].begin() + out[i - 1].after))
                    continue; // the ones between the two were counted for the one before
                const auto same_at = [&](int by) { return at_a + by >= a && at_a + by < a_to && at_b + by >= b && at_b + by < b_to && numbers[0][at_a + by] == numbers[1][at_b + by]; };
                for (int by = -1; same_at(by); by--)
                    out[i].count++;
                for (int by = 1; same_at(by); by++)
                    out[i].count++;
            }
            // the row that only goes up in the second text too and has the most lines in it. best is how many there are up to a place in it
            // and which one is the last of them (a binary indexed tree)
            std::vector<std::pair<int, int>> best(b_to - b + 1, { 0, -1 });
            std::vector<int> before(out.size(), -1);
            std::pair<int, int> most = { 0, -1 };
            for (int i = 0; i < (int)out.size(); i++) {
                std::pair<int, int> until = { 0, -1 };
                for (int k = out[i].after - b; k > 0; k &= k - 1)
                    until = larger(until, best[k]);
                before[i] = until.second;
                const std::pair<int, int> now = { until.first + out[i].count, i };
                for (int k = out[i].after - b + 1; k <= b_to - b; k += k & -k)
                    best[k] = larger(best[k], now);
                if (now.first > most.first)
                    most = now;
            }
            std::vector<t_same> row;
            for (int i = most.second; i >= 0; i = before[i])
                row.push_back(out[i]);
            std::reverse(row.begin(), row.end());
            return row;
        }
        void forget(int a, int a_to, int b, int b_to) {
            for (int i = a; i < a_to; i++)
                times[0][numbers[0][i]] = 0;
            for (int i = b; i < b_to; i++)
                times[1][numbers[1][i]] = 0;
        }

        void look_closely(int a, int a_to, int b, int b_to) { // at the lines that are in both
            const int from[] = { a, b }, to[] = { a_to, b_to };
            for (int side = 0; side < 2; side++)
                for (int i = from[side]; i < to[side]; i++)
                    times[side][numbers[side][i]]++;
            for (int side = 0; side < 2; side++) {
                kept[side].clear(), kept_at[side].clear();
                for (int i = from[side]; i < to[side]; i++)
                    if (times[1 - side][numbers[side][i]] > 0)
                        kept[side].push_back(numbers[side][i]), kept_at[side].push_back(i);
            }
            forget(a, a_to, b, b_to);
            found.clear();
            fewest.a = kept[0].data(), fewest.b = kept[1].data();
            fewest.find(0, (int)kept[0].size(), 0, (int)kept[1].size());
            for (const t_same& part : found)
                for (int i = 0; i < part.count; i++)
                    add_to(same, kept_at[0][part.before + i], kept_at[1][part.after + i], 1);
        }

        // the same for a second text that's still being written. a line of the first one is only gone when something after it was found
        // again, and the more of them that takes out, the more it has to be
        void look_on(int a, int a_to, int b, int b_to) {
            for (; a < a_to && b < b_to && numbers[0][a] == numbers[1][b]; a++, b++)
                add_to(same, a, b, 1);
            std::vector<t_same> row = only_once(a, a_to, b, b_to);
            int there = 0;
            for (size_t i = row.size(); i-- > 0; ) {
                there += row[i].count;
                if ((row[i].before - (i > 0 ? row[i - 1].before : a)) - (row[i].after - (i > 0 ? row[i - 1].after : b)) > there * 3)
                    row.resize(i), there = 0;
            }
            for (const t_same& one : row) {
                look(a, one.before, b, one.after, 1);
                add_to(same, one.before, one.after, 1);
                a = one.before + 1, b = one.after + 1;
            }
            // the rest up to where what's found is worth the most. a line that says something is worth three that are gone
            const int rows = b_to - b, columns = smaller(a_to - a, rows * 3);
            if (rows == 0 || columns == 0 || rows > 400)
                return;
            enum e_how : unsigned char { found_it, gone, come };
            std::vector<int> worth(columns + 1);
            std::vector<unsigned char> how((size_t)(columns + 1) * (rows + 1), come);
            for (int x = 1; x <= columns; x++)
                worth[x] = -x, how[x] = gone;
            for (int y = 1; y <= rows; y++) {
                const int number = numbers[1][b + y - 1], gives = says[number] ? 3 : 1;
                unsigned char* const to = &how[(size_t)(columns + 1) * y];
                int last = 0; // without this line, for the one before
                for (int x = 1; x <= columns; x++) {
                    const int without = worth[x], with = last + gives;
                    if (worth[x - 1] - 1 > worth[x])
                        worth[x] = worth[x - 1] - 1, to[x] = gone;
                    if (numbers[0][a + x - 1] == number && with > worth[x])
                        worth[x] = with, to[x] = found_it;
                    last = without;
                }
            }
            std::vector<std::pair<int, int>> pairs; // from the last one back
            for (int x = (int)(std::max_element(worth.begin(), worth.end()) - worth.begin()), y = rows; x > 0; ) {
                const unsigned char as = how[(size_t)(columns + 1) * y + x];
                if (as == found_it)
                    pairs.push_back({ a + x - 1, b + y - 1 });
                x -= as != come, y -= as != gone;
            }
            for (size_t i = pairs.size(); i-- > 0; )
                add_to(same, pairs[i].first, pairs[i].second, 1);
        }

        // a few brackets and empty lines that happen to be the same between two parts that were written anew only make it harder to read
        void join() {
            const auto changed = [&](size_t n) { // the least of what's gone and what's come before that one
                const t_same none = { 0, 0, 0 }, before = n > 0 ? same[n - 1] : none, after = n < same.size() ? same[n] : t_same{ lines(0), lines(1), 0 };
                return smaller(after.before - before.before - before.count, after.after - before.after - before.count);
            };
            size_t out = 0;
            for (size_t n = 0; n < same.size(); n++) {
                const t_same part = same[n];
                bool nothing = part.count <= 3 && changed(n) >= part.count * 2 && changed(n + 1) >= part.count * 2;
                for (int i = 0; i < part.count && nothing; i++)
                    nothing = !says[numbers[0][part.before + i]];
                if (!nothing)
                    same[out++] = part;
            }
            same.resize(out);
        }

        // what was only put in or taken out can begin a line earlier when that one is the same as its last line, and so on. it's best
        // when it begins and ends before something that's far out, with an empty line over it
        void slide(bool growing) {
            if (!growing)
                same.push_back({ lines(0), lines(1), 0 }); // what's at the end can go up
            for (size_t n = 0; n < same.size(); n++) {
                t_same none = { 0, 0, 0 };
                t_same& before = n > 0 ? same[n - 1] : none;
                t_same& after = same[n];
                const int gone = after.before - before.before - before.count, come = after.after - before.after - before.count, count = gone + come;
                if ((gone > 0) == (come > 0))
                    continue;
                const int side = gone > 0 ? 0 : 1, from = side == 0 ? before.before + before.count : before.after + before.count;
                const bool ends = after.before + after.count == lines(0) && after.after + after.count == lines(1); // nothing changed after it
                int up = 0, down = 0;
                while (up < before.count - (n > 1 ? 1 : 0) && line(side, from - up - 1) == line(side, from + count - up - 1))
                    up++;
                while (down < after.count - (ends ? 0 : 1) && line(side, from + down) == line(side, from + count + down))
                    down++;
                int best = 0, least = 1 << 30;
                for (int by = -up; by <= down && up + down > 0; by++)
                    if (const int now = cost(side, from + by) + cost(side, from + count + by); now <= least)
                        best = by, least = now;
                before.count += best;
                after.before += best, after.after += best, after.count -= best;
            }
            std::erase_if(same, [](const t_same& part) { return part.count == 0; });
        }
        int cost(int side, int i) const { // of it beginning or ending before that line
            if (i == 0)
                return 0;
            int next = i, in = -1;
            while (next < lines(side) && (in = indent(line(side, next))) < 0)
                next++;
            if (next == lines(side))
                return 0;
            const std::string_view text = line(side, next), begins = text.substr(text.find_first_not_of(" \t"));
            const bool closes = begins[0] == '}' || begins[0] == ')' || begins[0] == ']' || begins.starts_with("end") || begins.starts_with("else");
            return smaller(in, 60) * 2 + (closes ? 30 : 0) + (next > i ? 5 : 0) - (indent(line(side, i - 1)) < 0 ? 6 : 0);
        }
        static int indent(std::string_view of) { // -1 when there's nothing in it
            int columns = 0;
            for (const char c : of)
                if (c != ' ' && c != '\t')
                    return columns;
                else
                    columns += c == '\t' ? 4 : 1;
            return -1;
        }
    };

    // the words of the lines that changed and the signs between them. which line became which goes by how much of the two is the same
    struct t_words {
        const std::string_view texts[2];
        const std::vector<int>* const begins[2];
        struct t_word { int begin, end, number, weight; };
        struct t_times { int number, times, weight; }; // a word that's in a line that often
        struct t_line { int begin, end, first, last, weight; }; // of its words and of its times
        std::vector<t_word> words[2]{};
        std::vector<t_times> all[2];
        std::vector<t_line> lines[2];
        t_numbers numbers;
        int longer = 0; // words that have more than one letter
        std::vector<int> times, seen, row[2];
        std::vector<t_same> found;
        t_fewest fewest{ nullptr, nullptr, found, 0, {}, {} };

        void split(int side, int from, int until) {
            words[side].clear(), lines[side].clear();
            const char* const text = texts[side].data();
            for (int i = from; i < until; i++) {
                const std::string_view line = line_of(texts[side], *begins[side], i);
                const int end = (int)(line.data() + line.size() - text);
                lines[side].push_back({ (int)words[side].size(), 0, 0, 0, 0 });
                for (int at = (*begins[side])[i]; at < end; ) {
                    const int start = at++;
                    const e_character kind = kind_of(text[start]);
                    while (kind == letter && at < end && kind_of(text[at]) == letter)
                        at++;
                    longer += at > start + 1;
                    words[side].push_back({ start, at, (unsigned char)text[start], kind == letter ? (at - start) * 3 : kind == blank ? 0 : 1 });
                }
                lines[side].back().end = (int)words[side].size();
            }
        }
        void count(int side) {
            all[side].clear();
            for (t_word& word : words[side])
                if (word.end - word.begin > 1) // the numbers below 256 are for one alone
                    word.number = 256 + numbers.of(texts[side].substr(word.begin, word.end - word.begin));
            seen.resize(256 + numbers.slots.size(), -1);
            for (t_line& line : lines[side]) {
                line.first = (int)all[side].size();
                for (int i = line.begin; i < line.end; i++) {
                    const t_word& word = words[side][i];
                    line.weight += word.weight;
                    if (word.weight == 0)
                        continue;
                    if (int& at = seen[word.number]; at < line.first)
                        at = (int)all[side].size(), all[side].push_back({ word.number, 1, word.weight });
                    else
                        all[side][at].times++;
                }
                line.last = (int)all[side].size();
            }
            for (const t_times& word : all[side])
                seen[word.number] = -1;
        }

        void take(const t_line& line, bool there) { // the line of the first text that others are held against
            for (int i = line.first; i < line.last; i++)
                times[all[0][i].number] = there ? all[0][i].times : 0;
        }
        static constexpr int least = 45; // that two lines have to be alike
        int alike(const t_line& a, const t_line& b) const { // from 0 to 100, how much of the two is in both
            const int weight = a.weight + b.weight;
            if (smaller(a.weight, b.weight) * 200 < weight * least || weight == 0)
                return 0;
            int both = 0;
            for (int i = b.first; i < b.last; i++)
                both += smaller(times[all[1][i].number], all[1][i].times) * all[1][i].weight;
            return (int)(both * 200ll / weight);
        }

        void find_pairs(const t_change& change) {
            const int rows = change.before_end - change.before, columns = change.after_end - change.after;
            pairs.clear();
            if (rows <= 0 || columns <= 0 || larger(rows, columns) > 10000)
                return;
            split(0, change.before, change.before_end), split(1, change.after, change.after_end);
            numbers.start(longer);
            count(0), count(1);
            times.resize(seen.size(), 0);
            for (int i = 0; rows == columns && i < rows && (int)pairs.size() == i; i++) { // often it's just one after the other
                take(lines[0][i], true);
                if (alike(lines[0][i], lines[1][i]) >= least)
                    pairs.push_back({ i, i });
                take(lines[0][i], false);
            }
            if ((int)pairs.size() < rows)
                pair_up(rows, columns);
        }
        std::vector<std::pair<int, int>> pairs; // of lines

        // the ones that are the most alike all together, in the same order. when there are many lines only the ones about as far down
        void pair_up(int rows, int columns) {
            pairs.clear();
            const int most = smaller(20000, 1000000 / ((int)all[1].size() / columns + 1));
            const int around = (long long)rows * columns <= most ? columns : larger(most / rows / 2, 2);
            if (rows > 3000 || columns > 3000)
                return;
            std::vector<int> worth(columns + 1, 0);
            std::vector<unsigned char> paired;
            struct t_part { int from, to; size_t at; };
            std::vector<t_part> parts; // of each row
            for (int x = 1; x <= rows; x++) {
                const int center = (int)((long long)x * columns / rows), from = larger(center - around, 1), until = smaller(center + around, columns);
                const int filled = parts.empty() ? columns : parts.back().to;
                for (int y = filled + 1; y <= until; y++)
                    worth[y] = worth[filled];
                parts.push_back({ from, until, paired.size() });
                take(lines[0][x - 1], true);
                int last = worth[from - 1];
                for (int y = from; y <= until; y++) {
                    const int much = alike(lines[0][x - 1], lines[1][y - 1]), without = worth[y];
                    worth[y] = larger(worth[y], worth[y - 1]);
                    const bool with = much >= least && last + much > worth[y];
                    if (with)
                        worth[y] = last + much;
                    paired.push_back(with ? 2 : worth[y] > without ? 1 : 0);
                    last = without;
                }
                take(lines[0][x - 1], false);
            }
            for (int x = rows, y = columns; x > 0 && y > 0; ) {
                const t_part& part = parts[x - 1];
                y = smaller(y, part.to);
                const int how = y < part.from ? 0 : paired[part.at + y - part.from];
                if (how == 2)
                    pairs.push_back({ x - 1, y - 1 });
                x -= how != 1, y -= how != 0;
            }
            std::reverse(pairs.begin(), pairs.end());
        }

        void mark(const t_line& a, const t_line& b, std::vector<t_span>* removed, std::vector<t_span>* added) {
            const t_line* const both[] = { &a, &b };
            for (int side = 0; side < 2; side++) {
                row[side].clear();
                for (int i = both[side]->begin; i < both[side]->end; i++)
                    row[side].push_back(words[side][i].number);
            }
            const int sizes[] = { (int)row[0].size(), (int)row[1].size() };
            found.clear();
            fewest.a = row[0].data(), fewest.b = row[1].data();
            fewest.enough = sizes[0] + sizes[1] < 2000 ? 100 : 20;
            fewest.find(0, sizes[0], 0, sizes[1]);
            // a sign or a space between two words that changed goes with them
            int kept = 0;
            std::erase_if(found, [&](const t_same& part) {
                int weight = 0;
                for (int i = 0; i < part.count; i++)
                    weight += words[0][a.begin + part.before + i].weight;
                const bool first = part.before == 0 && part.after == 0, last = part.before + part.count == sizes[0] && part.after + part.count == sizes[1];
                if (!first && !last && weight <= 2)
                    return true;
                kept += weight;
                return false;
            });
            if (kept * 6 < a.weight + b.weight) // nearly all of it changed
                return;
            found.push_back({ sizes[0], sizes[1], 0 });
            for (int side = 0; side < 2; side++) {
                int from = 0;
                for (const t_same& part : found) {
                    const t_word* const in = words[side].data() + both[side]->begin;
                    const int next = side == 0 ? part.before : part.after;
                    int until = next;
                    if (std::any_of(in + from, in + until, [](const t_word& word) { return word.weight > 0; })) { // not the space around it
                        while (in[from].weight == 0)
                            from++;
                        while (in[until - 1].weight == 0)
                            until--;
                    }
                    if (from < until)
                        (side == 0 ? removed : added)->push_back({ in[from].begin, in[until - 1].end });
                    from = next + part.count;
                }
            }
        }
    };

    void split(std::string_view text, std::vector<int>* begins) { // the text after the last newline is a line too, when there is any
        begins->clear();
        for (size_t at = 0; at < text.size(); ) {
            begins->push_back((int)at);
            const void* const found = memchr(text.data() + at, '\n', text.size() - at);
            at = found ? (size_t)((const char*)found - text.data()) + 1 : text.size();
        }
        begins->push_back((int)text.size());
    }

    // how many characters the two have in common at their start
    size_t same_start(std::string_view a, std::string_view b) {
        const size_t most = smaller(a.size(), b.size());
        size_t i = 0;
        while (i + 64 <= most && memcmp(a.data() + i, b.data() + i, 64) == 0)
            i += 64;
        while (i < most && a[i] == b[i])
            i++;
        return i;
    }
    size_t same_end(std::string_view a, std::string_view b) {
        const size_t most = smaller(a.size(), b.size());
        const char* const a_end = a.data() + a.size(), * const b_end = b.data() + b.size();
        size_t i = 0;
        while (i + 64 <= most && memcmp(a_end - i - 64, b_end - i - 64, 64) == 0)
            i += 64;
        while (i < most && a_end[-(ptrdiff_t)i - 1] == b_end[-(ptrdiff_t)i - 1])
            i++;
        return i;
    }
}

std::string_view t_compared::line(std::string_view text, bool of_after, int i) const { return line_of(text, of_after ? after : before, i); }

int t_compared::changed(bool of_after) const {
    int out = 0;
    for (const t_change& change : changes)
        out += of_after ? change.after_end - change.after : change.before_end - change.before;
    return out;
}

void celosia::code::compare(std::string_view before, std::string_view after, t_compared* to, bool growing) {
    split(before, &to->before), split(after, &to->after);
    to->changes.clear();
    t_comparison look(before, after, *to);
    const bool open = growing && !after.empty() && after.back() != '\n'; // its last line isn't finished
    const int a_to = look.lines(0), b_to = look.lines(1) - open;

    // most of the time nearly all of it is the same, that doesn't have to be split up
    const int start = (int)same_start(before, after);
    const auto until = [&](const std::vector<int>& begins) { return (int)(std::upper_bound(begins.begin(), begins.end(), start) - begins.begin()) - 1; };
    const int front = smaller(smaller(until(to->before), until(to->after)), smaller(a_to, b_to));
    int back = 0;
    if (!growing) {
        const int end = (int)same_end(before.substr(to->before[front]), after.substr(to->after[front]));
        const auto after_it = [&](const std::vector<int>& begins, size_t size) { return (int)(begins.end() - 1 - std::upper_bound(begins.begin() + front, begins.end() - 1, (int)size - end)); };
        back = smaller(after_it(to->before, before.size()), after_it(to->after, after.size()));
    }
    look.number(front, a_to - back, b_to - back);
    add_to(look.same, 0, 0, front);
    if (growing)
        look.look_on(front, a_to, front, b_to);
    else
        look.look(front, a_to - back, front, b_to - back);
    add_to(look.same, a_to - back, b_to - back, back);
    look.join();
    look.slide(growing);

    int a = 0, b = 0;
    for (const t_same& part : look.same) {
        if (part.before > a || part.after > b)
            to->changes.push_back({ a, part.before, b, part.after });
        a = part.before + part.count, b = part.after + part.count;
    }
    to->until = growing ? a : a_to;
    for (int i = a; open && i < smaller(a + b_to - b + 2, a_to); i++)
        if (look.line(0, i).starts_with(look.line(1, b_to))) { // it could still become one that's there already, that's not something new
            to->after.pop_back();
            break;
        }
    if (to->until > a || to->lines(true) > b)
        to->changes.push_back({ a, to->until, b, to->lines(true) });
}

void celosia::code::changed_words(std::string_view before, std::string_view after, const t_compared& compared, const t_change& change, std::vector<t_span>* removed, std::vector<t_span>* added) {
    t_words words{ { before, after }, { &compared.before, &compared.after } };
    words.find_pairs(change);
    for (const auto& [x, y] : words.pairs)
        words.mark(words.lines[0][x], words.lines[1][y], removed, added);
}
