#include "../ui.h"
#include "table_rows.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <numeric>
#include <unordered_map>
#include <utility>

using namespace celosia;
using namespace celosia::widgets;

// a row's key and texts

static void write_number(std::string* out, const t_table_value& value, int digits, const char* unit) {
    char text[400];
    char* const end = text + sizeof(text);
    std::to_chars_result to{};
    if (value.type == t_table_value::whole)
        to = std::to_chars(text, end, value.integer);
    else if (value.type == t_table_value::natural)
        to = std::to_chars(text, end, (uint64_t)value.integer);
    else if (digits >= 0)
        to = std::to_chars(text, end, value.fraction, std::chars_format::fixed, digits);
    else if (value.type == t_table_value::single_precision)
        to = std::to_chars(text, end, (float)value.fraction);
    else
        to = std::to_chars(text, end, value.fraction);
    out->assign(text, to.ptr).append(unit);
}

std::string_view celosia::widgets::text_of(t_table_value* value, const t_table_column& column) {
    if (value->kind == t_table_value::text)
        return value->shown;
    if (value->kind != t_table_value::number)
        return {};
    write_number(&value->own, *value, column.digits, column.unit);
    return value->own;
}

static uint64_t number_key(const t_table_value& value) {
    if (value.kind == t_table_value::nothing)
        return no_sort_key;
    if (value.kind == t_table_value::flag || value.type == t_table_value::natural)
        return (uint64_t)value.integer;
    return value.type == t_table_value::whole ? sort_key(value.integer) : sort_key(value.fraction);
}

static const t_table_get& sorted_by(const t_table_column& column) { return column.by ? column.by : column.show; }

namespace {
    struct t_key { // of a single row
        bool is_text = false;
        uint64_t number = no_sort_key;
        std::string text;
        uint32_t says = 0; // another number when something else is there, 0 when nothing was read
        bool none() const { return is_text ? text.empty() : number == no_sort_key; }
        bool operator<(const t_key& other) const { return is_text ? text < other.text : number < other.number; }
        bool operator==(const t_key& other) const { return is_text ? text == other.text : number == other.number; }
    };
}

static void read_key(const t_table_source& source, const t_table_get& get, int row, t_key* to, bool only_says = false) {
    static thread_local t_table_value value;
    source.get(source.rows, row, get, &value);
    to->is_text = get.kind == t_table_value::text;
    if (!to->is_text) {
        to->number = number_key(value);
        to->says = larger(hash_of(to->number), 1u);
        return;
    }
    if (value.kind != t_table_value::text)
        value.shown = {};
    to->says = larger(hash_bytes(value.shown.data(), value.shown.size()), 1u);
    if (only_says)
        return;
    to->text.clear();
    add_sort_key(to->text, value.shown);
}

static uint32_t says_of(const t_table_source& source, const t_table_get& get, int row) {
    static thread_local t_key key;
    read_key(source, get, row, &key, true);
    return key.says;
}

void t_shown_rows::read_texts(const t_table_source& source, int row, std::string* to) const {
    static thread_local t_table_value value;
    for (const int i : find_in) {
        const t_table_column& column = source.column(source.columns, i);
        const t_table_get& get = column.show.kind != t_table_value::nothing ? column.show : column.by;
        if (!get || get.kind == t_table_value::flag)
            continue;
        source.get(source.rows, row, get, &value);
        add_plain(*to, text_of(&value, column));
        *to += '\n'; // so no word is found from one into the next
    }
}

// what changed

namespace {
    struct t_run { int from, to, count; }; // rows next to each other that all went the same way: the one that was at from is at to
}

// where the rows went when some were taken out and others put in. only a few are looked at: ahead from one that's still there in steps that
// get larger, up to one that isn't, and the ones between two that went the same way did that, too. was and is: what the key of a row says,
// before and now. others: rows that aren't the ones they were, as far as that's known. what's in none of the runs is gone, new or only moved
template<class T, class F> static std::vector<t_run> still_there(int before, int now, const std::vector<int>& others, const T& was, const F& is) {
    std::vector<t_run> out;
    int tries = 100000;
    size_t next = 0; // of the others
    for (int from = 0, to = 0; from < before && to < now;) {
        const uint32_t was_here = was(from), is_here = is(to);
        for (int i = 1; was_here != is_here; i++) { // one was taken out, one was put in, or it's another one in its place
            const bool old = from + i < before, look = to + i < now && tries-- > 0;
            const uint32_t is_there = look ? is(to + i) : 0;
            const bool gone = old && was(from + i) == is_here, added = look && is_there == was_here, instead = old && look && was(from + i) == is_there;
            if (gone || added || instead) {
                from += gone || !added ? i : 0;
                to += gone ? 0 : i;
                break;
            }
            if (!old && !look)
                return out;
        }
        int same = 1, differs = smaller(before - from, now - to); // so many are, and the one there isn't or there's none
        while (next < others.size() && others[next] <= to)
            next++;
        if (from == to && next < others.size())
            differs = smaller(differs, others[next] - to);
        for (int step = 1; differs - same > 0;) {
            const int at = same - 1 + smaller(step, (differs - same + 2) / 2);
            if (was(from + at) == is(to + at))
                same = at + 1, step = smaller(step * 2, 1 << 28);
            else
                differs = at;
        }
        out.push_back({ from, to, same });
        from += same, to += same;
    }
    return out;
}

bool t_shown_rows::is_known(const t_table_source& source, const t_table_get* key, int row) const { // the same one is still there
    const int place = place_of(row);
    return !key || place >= (int)ids.size() || says_of(source, *key, row) == ids[place];
}

bool t_shown_rows::is_another(const t_table_source& source, int row) const { // in what it's sorted by or searched for
    const int place = place_of(row);
    if (order && place < (int)says.size() && says[place] != 0 && says_of(source, sorted_by(source.column(source.columns, by)), row) != says[place])
        return true;
    if (words.empty() || !texts || place >= texts->count())
        return false;
    static thread_local std::string text;
    text.clear();
    read_texts(source, row, &text);
    return text != (*texts)[place];
}

void t_shown_rows::give_places() { // from here on a row can have another number than its place
    if (!places_of.empty())
        return;
    places_of.resize(rows);
    std::iota(places_of.begin(), places_of.end(), 0);
    rows_at = places_of;
}

void t_shown_rows::take_place(int place, int why) { // its row is gone
    rows_at[place] = why;
    if (taken.size() <= (size_t)place / 64)
        taken.resize((size_t)places / 64 + 1);
    taken[(size_t)place / 64] |= 1ull << (place % 64);
    some_left = true;
}

void t_shown_rows::move(const t_table_source& source, const t_table_get* key, int count, const std::vector<int>& others) { // the places go with the rows
    const int before = rows, at_once = 10000; // so many new ones are read right away, there may be a second time in this frame. update() reads the others
    std::vector<t_run> runs = { { 0, 0, smaller(before, count) } };
    if (key)
        runs = still_there(before, count, others, [&](int row) { return ids[place_of(row)]; }, [&](int row) { return says_of(source, *key, row); });
    if (before == 0 || (runs.size() == 1 && runs[0].from == 0 && runs[0].to == 0 && runs[0].count == before)) { // others came after them, or none did
        for (; rows < count; rows++, places++)
            if (!places_of.empty()) {
                places_of.push_back(places);
                rows_at.push_back(rows);
            }
        for (int row = before; key && row < count && count - before <= at_once; row++)
            ids.push_back(says_of(source, *key, row));
        return;
    }
    give_places();
    rows = count;
    struct t_left { int place; bool replaced; }; // a row that isn't in a run. replaced: another one came where it was
    std::vector<t_left> left;
    std::vector<int> now = std::exchange(spare, {}), came;
    now.resize(count);
    int from = 0, to = 0;
    const auto between = [&](int next_from, int next_to) {
        for (; from < next_from; from++)
            left.push_back({ places_of[from], to < next_to });
        for (; to < next_to; to++) {
            came.push_back(to);
            now[to] = -1;
        }
    };
    for (const t_run& run : runs) {
        between(run.from, run.to);
        std::copy_n(places_of.begin() + run.from, run.count, now.begin() + run.to);
        if (run.from != run.to)
            for (int row = run.to; row < run.to + run.count; row++)
                rows_at[now[row]] = row;
        from = run.from + run.count, to = run.to + run.count;
    }
    between(before, count);
    const bool matches = key && (left.empty() || came.size() <= 100000);
    if (matches && !left.empty() && !came.empty()) { // one that's gone here and new there only moved
        std::unordered_map<uint32_t, int> there;
        for (const int row : came)
            there[says_of(source, *key, row)] = row;
        for (t_left& one : left)
            if (const auto it = there.find(ids[one.place]); it != there.end()) {
                now[it->second] = one.place;
                rows_at[one.place] = it->second;
                there.erase(it);
                one.place = -1;
            }
    }
    const int known_places = places;
    for (const int row : came)
        if (now[row] < 0) {
            now[row] = places++;
            rows_at.push_back(row);
            if (key && (int)came.size() <= at_once)
                ids.push_back(says_of(source, *key, row));
        }
    for (const t_left& one : left)
        if (one.place >= 0) // when two changed places and only one of them was seen, it's somewhere
            take_place(one.place, one.replaced && places > known_places ? nobody_knows : gone);
    if (were_at.empty()) {
        were_at = std::exchange(places_of, std::move(now));
        tells = matches;
    }
    else { // it's the second time in this frame
        spare = std::exchange(places_of, std::move(now));
        tells &= matches;
    }
    arranged++;
}

int t_shown_rows::went(const t_table_source& source, const t_table_get* key, int row) const {
    if (row < 0 || row >= (int)were_at.size())
        return gone;
    int now = rows_at[were_at[row]];
    if (const auto it = renewed.find(were_at[row]); it != renewed.end())
        now = rows_at[it->second];
    if (now < 0) // one from the end may have come in place of another one without anybody having seen it
        return row < rows ? now : nobody_knows;
    return is_known(source, key, now) ? now : nobody_knows;
}

void t_shown_rows::renew(const std::vector<int>& changed) { // rows that have something else in them get another place, and go in order like new ones
    if (changed.empty())
        return;
    give_places();
    for (const int row : changed) {
        renewed[places_of[row]] = places;
        take_place(places_of[row], gone);
        places_of[row] = places++;
        rows_at.push_back(row);
    }
    arranged++;
}

void t_shown_rows::follow(const t_table_source& source, const t_wanted& now) {
    until = std::chrono::steady_clock::now() + std::chrono::microseconds((int64_t)(table_reads * 1e6f));
    tells = false;
    if (!keys && !sorting)
        renewed.clear();
    if (!were_at.empty())
        spare = std::exchange(were_at, {});
    const int count = larger(source.count, 0), before = rows;
    const bool told = now.version != version; // that something changed
    version = now.version;
    if (!order && !keys && !sorting && words.empty()) { // they're where the app has them
        arranged += count < rows;
        rows = places = in_order = count;
        places_of = {}, rows_at = {}, ids = {}, taken = {}, spare = {};
        return;
    }
    if (told || count != before) {
        hurry = told || (hurry && to_look_at > 0);
        to_look_at = count;
    }
    if (version != 0 && to_look_at == 0 && !told && count == before)
        return;

    const bool can_tell = now.key && (int)ids.size() == places;
    std::vector<int> others, changed; // rows that aren't the ones they were, and those that have something else in them
    const auto sorted = [](std::vector<int>& all) {
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
    };
    const auto move = [&] {
        sorted(others);
        this->move(source, can_tell ? now.key : nullptr, count, others);
        others.clear();
    };
    const auto all_again = [&] {
        old_order = old_texts = true;
        if (!can_tell)
            ids.clear();
    };
    const auto look_at_these = [&] { // others may have come in their place
        if (can_tell && now.also)
            for (const int row : *now.also)
                if (row >= 0 && row < smaller(before, count) && !is_known(source, now.key, row))
                    others.push_back(row);
    };
    const int first = larger(now.first, 0), last = smaller(now.last, this->count());
    if (count != before) {
        for (int i = first; i < last && can_tell; i++)
            if (const int row = (*this)[i]; row < count && !is_known(source, now.key, row))
                others.push_back(row);
        look_at_these();
        move();
        if (!can_tell && count < before) // any of them may be gone
            all_again();
    }
    else if (told)
        look_at_these();

    // the ones on the screen are looked at every time, and some of the others
    int looked = 0;
    const auto look_at = [&](int row) {
        looked++;
        if (!is_known(source, now.key, row))
            others.push_back(row);
        else if (is_another(source, row))
            changed.push_back(row);
    };
    const bool busy = keys || sorting || finding || old_order || old_texts || find_again || (!words.empty() && !texts); // what they're compared with is still being read
    if (!old_order)
        for (int i = first; i < last; i++)
            if (const int row = (*this)[i]; row >= 0 && row < rows)
                look_at(row);
    if (!busy) {
        const int at_least = 4000 / (1 + (now.key ? 1 : 0) + (words.empty() ? 0 : (int)find_in.size()));
        int some = 0;
        for (; some < rows && (some < at_least || (hurry && (some % 128 != 0 || std::chrono::steady_clock::now() < until))); some++) {
            looked_at = looked_at + 1 < rows ? looked_at + 1 : 0;
            look_at(looked_at);
        }
        to_look_at = larger(to_look_at - some, 0);
    }
    if (version != 0 && to_look_at > 0)
        ui::animate();
    if (can_tell && (!others.empty() || (told && count == before))) {
        if (!others.empty()) // there may be more of them
            to_look_at = rows;
        if ((int)ids.size() == places)
            move();
        others.clear(); // when too many came for that it's done in the next frame
    }
    changed.insert(changed.end(), others.begin(), others.end()); // without a key they're all the same ones
    sorted(changed);
    if ((int)changed.size() <= smaller(8 + looked / 8, 1000))
        renew(changed);
    else if (!busy) // it's faster to read all of them
        all_again();
}

void t_shown_rows::start_over() { // most places are of rows that are gone, so they're given out again
    const auto by_row = [&](auto& all) {
        auto before = std::exchange(all, {});
        if (before.empty())
            return;
        before.resize(places);
        all.resize(rows);
        for (int row = 0; row < rows; row++)
            all[row] = before[place_of(row)];
    };
    if ((int)ids.size() < places)
        ids.clear();
    by_row(ids), by_row(says), by_row(has);
    if (order) {
        order = std::make_shared<t_in_order>(*order);
        lent = false;
        for (int& place : order->rows)
            place = row_at(place);
    }
    for (int& place : found)
        place = row_at(place);
    old_order |= keys || sorting;
    keys.reset(), sorting.reset(), texts.reset(), finding.reset();
    places_of.clear(), rows_at.clear(), taken.clear(), renewed.clear();
    places = in_order = rows;
}

int t_shown_rows::position_of(int row) const {
    if (row < 0 || row >= rows)
        return -1;
    if (!order && !searched)
        return row;
    const std::vector<int>& all = searched ? found : order->rows;
    const auto at = std::find(all.begin(), all.end(), place_of(row));
    return at != all.end() ? (int)(at - all.begin()) : -1;
}

// sorting

template<class T, class F> static bool read_some(const T& until, int from, int count, const F& read) { // true when that was the last one
    do
        for (const int end = smaller(from + 128, count); from < end; from++)
            read(from);
    while (from < count && std::chrono::steady_clock::now() < until);
    return from == count;
}

template<class T> static bool there(std::optional<t_loading<T>>& loading) {
    if (!loading)
        return false;
    if (!platform::on_screen())
        loading->get(); // so it always takes as many frames
    if (!loading->ready())
        ui::animate_in(0.1f); // it wakes the ui
    return loading->ready();
}

// those that got their places after the ones up to from go where they belong, and the ones that are gone go
void t_shown_rows::put_in_order(const t_table_source& source, int from, bool some_left) {
    if (lent)
        order = std::make_shared<t_in_order>(*order);
    lent = false;
    std::vector<int>& all = order->rows;
    std::vector<char>& like_last = order->like_last;
    const t_table_get& get = sorted_by(source.column(source.columns, by));
    std::unordered_map<int, int> was_at; // new places, and where the row was up to now
    says.resize(from), says.resize(places);
    taken.resize((size_t)places / 64 + 1);
    const auto left = [&](int place) { return (taken[(size_t)place / 64] >> (place % 64) & 1) != 0; };
    size_t to = (some_left ? std::find_if(all.begin(), all.end(), left) : all.end()) - all.begin();
    bool like = to > 0; // one with the same key is in there
    for (size_t i = to, with_key = all.size() - order->without; i < all.size(); i++) {
        like &= like_last[i] != 0;
        int place = all[i];
        if (left(place)) {
            for (auto it = renewed.find(place); it != renewed.end(); it = renewed.find(place))
                place = it->second;
            if (place == all[i] || row_at(place) < 0 || says_of(source, get, row_at(place)) != says[all[i]]) {
                was_at[place] = (int)to;
                order->without -= i >= with_key;
                continue;
            }
            says[place] = says[all[i]]; // something else in it changed
        }
        all[to] = place;
        like_last[to++] = like;
        like = true;
    }
    all.resize(to), like_last.resize(to);
    std::vector<int> new_ones;
    for (int place = from; place < places; place++)
        if (says[place] == 0 && row_at(place) >= 0)
            new_ones.push_back(place);
    if (new_ones.empty())
        return;
    arranged++;
    if (new_ones.size() > 2000) { // at the end until all of them are sorted again
        all.insert(all.end(), new_ones.begin(), new_ones.end());
        like_last.resize(all.size());
        order->without = 0;
        old_order |= !keys && !sorting;
        return;
    }

    t_key key;
    int others = 0, same = -1; // the last one with that key which was looked at
    const auto position = [&](const t_key& of, bool after_same) { // behind those that come before it
        int from = 0, to = (int)all.size() - order->without;
        for (same = -1; from < to;) {
            const int middle = from + (to - from) / 2;
            int at = middle; // one that isn't what it was when it was put there says nothing, it's going to be somewhere else
            for (; at < to; at++, others++) {
                read_key(source, get, row_at(all[at]), &key);
                if (key.says == says[all[at]] || others > 1000)
                    break;
            }
            const bool is_same = at < to && key == of;
            same = is_same ? at : same;
            if (at < to && !key.none() && (is_same ? after_same : down ? of < key : key < of))
                from = at + 1;
            else
                to = middle;
        }
        return from;
    };
    struct t_new { t_key key; int place, at; bool like; };
    std::vector<t_new> came;
    for (const int place : new_ones) {
        t_new one = { {}, place, (int)all.size(), false };
        read_key(source, get, row_at(place), &one.key);
        says[place] = one.key.says;
        if (!one.key.none()) {
            one.at = position(one.key, true);
            one.like = same >= 0;
            if (const auto was = was_at.find(place); was != was_at.end() && one.like && was->second < one.at) { // it goes as far as it has to, so not behind all of the same ones
                const int first = position(one.key, false);
                one.like = was->second > first;
                one.at = larger(was->second, first);
                if (!one.like)
                    std::fill(like_last.begin() + first, like_last.begin() + same + 1, true);
            }
        }
        came.push_back(std::move(one));
    }
    old_order |= others > 1000 && !keys && !sorting;
    std::stable_sort(came.begin(), came.end(), [&](const t_new& a, const t_new& b) { return a.at != b.at ? a.at < b.at : a.key.none() || b.key.none() ? !a.key.none() && b.key.none() : down ? b.key < a.key : a.key < b.key; });
    size_t end = all.size();
    all.resize(end + came.size()), like_last.resize(all.size());
    for (size_t i = came.size(); i-- > 0;) {
        const t_new& one = came[i];
        std::copy_backward(all.begin() + one.at, all.begin() + end, all.begin() + end + i + 1);
        std::copy_backward(like_last.begin() + one.at, like_last.begin() + end, like_last.begin() + end + i + 1);
        all[one.at + i] = one.place;
        like_last[one.at + i] = i > 0 && came[i - 1].at == one.at ? came[i - 1].key == one.key : one.like;
        order->without += one.key.none();
        end = one.at;
    }
}

void t_shown_rows::take(t_order sorted) {
    order = std::move(sorted);
    lent = false;
    arranged++;
    ui::animate();
}

void t_shown_rows::sort(const t_table_source& source, const t_wanted& now) {
    if (now.by < 0 || now.by >= source.column_count) {
        keys.reset(), sorting.reset();
        by = keys_by = -1;
        old_order = false;
        if (order)
            take(nullptr);
        return;
    }
    const auto done = [&](t_order sorted, bool turned) {
        by = keys_by;
        down = turned;
        if (!keys_say.empty())
            says = std::exchange(keys_say, {});
        take(std::move(sorted));
        put_in_order(source, sorting_to, true); // some came or went since it began
    };
    if (there(sorting)) {
        t_order sorted = std::move(sorting->get());
        sorting.reset();
        done(std::move(sorted), sorting_down);
    }
    else if (order && (some_left || in_order < places))
        put_in_order(source, in_order, some_left);
    if ((by != now.by || old_order) && !keys && !sorting) { // one that's on its way is finished, those that are the same in the next one stay in that order
        keys = std::make_unique<t_keys>();
        keys_say.clear();
        keys_by = now.by;
        old_order = false;
    }
    if (keys && keys_by == now.by)
        sorting_down = now.down;
    if (keys) {
        t_key key;
        const t_table_get& get = sorted_by(source.column(source.columns, keys_by));
        const bool numbers = get.kind != t_table_value::text;
        const bool all = read_some(until, (int)keys_say.size(), places, [&](int place) {
            if (const int row = row_at(place); row >= 0)
                read_key(source, get, row, &key);
            else
                key = {};
            keys_say.push_back(key.says);
            if (numbers)
                keys->numbers.push_back(key.number);
            else {
                keys->texts.all += key.text;
                keys->texts.end_one();
            }
        });
        ui::animate();
        if (!all)
            return;
        // on top of how they are now, so those that are the same in this column stay sorted by the last one
        auto make = [before = order, all = order ? std::vector<int>() : places_of, count = rows, keys = std::shared_ptr<t_keys>(std::move(keys)), numbers, down = sorting_down]() mutable -> t_order {
            if (!before && all.empty()) {
                all.resize(count);
                std::iota(all.begin(), all.end(), 0);
            }
            const std::vector<int>& from = before ? before->rows : all;
            const auto out = std::make_shared<t_in_order>(numbers ? celosia::in_order(from, keys->numbers) : celosia::in_order(from, keys->texts));
            if (down)
                out->turn_around();
            return out;
        };
        sorting_to = places;
        if (rows <= (numbers ? 30000 : 5000))
            done(make(), sorting_down);
        else {
            sorting.emplace(std::move(make), ui::wake, true);
            lent = order != nullptr;
        }
    }
    else if (order && !sorting && by == now.by && down != now.down) {
        const auto make = [before = order]() -> t_order {
            const auto out = std::make_shared<t_in_order>(*before);
            out->turn_around();
            return out;
        };
        sorting_down = now.down;
        sorting_to = places;
        keys_by = by;
        if (rows <= 100000)
            done(make(), sorting_down);
        else {
            sorting.emplace(make, ui::wake, true);
            lent = true;
        }
        ui::animate();
    }
}

// searching

void t_shown_rows::show_found() {
    found_for = ++arranged;
    const int all = order ? (int)order->rows.size() : rows;
    const size_t known = has.size();
    has.resize(larger(known, (size_t)places)); // the others don't have them as far as anybody knows
    found.resize(all);
    size_t count = 0;
    for (int i = 0; i < all; i++) { // every second one may have them, so a processor has nothing to guess in here
        const int place = order ? order->rows[i] : place_of(i);
        found[count] = place;
        count += has[place] != 0;
    }
    found.resize(count);
    has.resize(known);
}

void t_shown_rows::search(const t_table_source& source, const t_wanted& now) {
    if (find != now.find) {
        find = now.find;
        std::vector<std::string> before = std::exchange(words, plain_words(find));
        find_again |= before != words;
    }
    if (words.empty()) {
        if (searched) {
            arranged++;
            ui::animate();
        }
        searched = find_again = old_texts = false;
        texts.reset(), finding.reset();
        found = {}, has = {};
        return;
    }
    if (there(finding)) {
        t_found& got = finding->get();
        texts = std::move(got.texts);
        has = std::move(got.has);
        finding.reset();
        searched = true;
        arranged++;
        ui::animate();
    }
    if (searched && (int)has.size() < places) { // those that came, also while the others are read again
        std::string text;
        read_some(until, (int)has.size(), places, [&](int place) {
            text.clear();
            if (const int row = row_at(place); row >= 0)
                read_texts(source, row, &text);
            has.push_back(row_at(place) >= 0 && has_words(text, words));
            if (texts && texts->count() == place) {
                texts->all += text;
                texts->end_one();
            }
            if (!has.back())
                return;
            if (order || (!found.empty() && row_at(place) < row_at(found.back())))
                arranged++;
            else if (found_for == arranged)
                found.push_back(place);
        });
        ui::animate();
    }
    if (!finding && (!texts || (old_texts && !find_again))) {
        texts = std::make_shared<t_many_texts>();
        old_texts = false;
        find_again = true;
    }
    if (find_again && !finding) {
        ui::animate();
        const bool all = texts->count() == places || read_some(until, texts->count(), places, [&](int place) {
            if (const int row = row_at(place); row >= 0)
                read_texts(source, row, &texts->all);
            texts->end_one();
        });
        if (all) {
            find_again = false;
            if (texts->all.size() < 1000000) {
                has = which_have(*texts, words);
                searched = true;
                arranged++;
            }
            else
                finding.emplace([texts = std::exchange(texts, nullptr), words = words]() mutable { // it gives them back
                    std::vector<char> has = which_have(*texts, words);
                    return t_found{ std::move(texts), std::move(has) };
                }, ui::wake, true);
        }
    }
    if (searched && found_for != arranged)
        show_found();
}

void t_shown_rows::let_go() {
    rows = 0;
    forget();
    looked_at = 0;
    says = {}, keys_say = {}, found = {}, has = {}, ids = {}, places_of = {}, rows_at = {}, were_at = {}, spare = {}, taken = {};
}

void t_shown_rows::forget() {
    order = nullptr;
    by = keys_by = -1;
    keys.reset(), sorting.reset(), texts.reset(), finding.reset();
    searched = old_order = old_texts = find_again = some_left = lent = tells = false;
    words.clear(), find.clear(), find_in.clear(), found.clear(), has.clear(), ids.clear(), places_of.clear(), rows_at.clear(), were_at.clear(), taken.clear(), renewed.clear();
    places = in_order = rows;
    to_look_at = 0;
    arranged++;
}

void t_shown_rows::update(const t_table_source& source, const t_wanted& now) {
    if (now.find_in && *now.find_in != find_in) {
        find_in = *now.find_in;
        texts.reset(), finding.reset();
    }
    sort(source, now);
    search(source, now);
    in_order = places;
    some_left = false;
    if (places > (rows > 0 ? 2 * rows + 1000 : 0))
        start_over();
    if (now.key && (order || keys || sorting || !words.empty()) && (int)ids.size() < places) // to know where they are when others come or go
        if (!read_some(until, (int)ids.size(), places, [&](int place) { ids.push_back(row_at(place) >= 0 ? says_of(source, *now.key, row_at(place)) : 0); }))
            ui::animate();
}
