#include "../ui.h"
#include "table_columns.h"
#include "table_rows.h"
#include <algorithm>
#include <bit>
#include <climits>
#include <utility>

// table(): the names of the columns, and under them a surface with those of the rows that show. in a frame the keys come first, then which
// rows there are and in which order (table_rows.h), how wide the columns are (table_columns.h) and at last what's drawn. where a row goes
// comes from its number alone, so the millionth one costs as much as the first

using namespace celosia;
using namespace celosia::widgets;
using accessibility::e_role;

static constexpr size_t followed_most = 100000; // picked rows that are looked for when the app's went somewhere else, with more it would take too long

namespace {
    struct t_remembered { // from one frame to the next
        t_shown_columns columns;
        std::string columns_text, found_last;
        float scale = 0.f, font_size = 0.f;
        int current = -1, position = -1, arranged = -1; // the row the keys are on, where it is and since when that's known
        int anchor = -1;                                // where shift starts
        int stop_row = -1, stop_at = -1;                // the one that tab stops at, and its position
        int left_row = -1, left_at = -1;                // the one that the keyboard was on before
        int first_shown = 0, last_shown = 0;            // and up to there
        int first_was = -1;                             // the row that was the first to show
        bool to_show = false;                           // the current one has to come into view
        bool to_top = false;                            // once they're in their new order
        double scrolled_before = 0.0;                   // while the app has none

        struct t_known { int row = -1; t_id id = 0; };
        std::vector<t_known> known;                     // rows that are followed when the app's went somewhere else
        enum { the_current, the_next, the_previous, the_anchor, the_first, the_last, others }; // in there, in front of the picked ones. next and previous are the closest that aren't picked
        bool only_some = false;                         // of the picked ones are in there, it's too many
        bool took_over = false;                         // the next one is the current one now, because that's gone
        bool rows_moved = false, taken_back = false;    // they did. taken_back: none is picked because the app has none for now
        int looked_at = 0;                              // of the picked ones
        uint64_t version = 0;
        int count_was = 0;                              // of the app's rows
        int picked_one = -1;                            // what the app had the last time
        t_picked_rows picked_many;

        float sideways = 0.f, sideways_to = 0.f;
        t_id name_at = 0;                               // the column's name that tab stops at
        float grabbed = 0.f, pressed_at = 0.f;          // where the mouse has something that it moves
        bool dragging = false;
        int held = -1, held_over = -1, clicks = 0;      // the position of the row that was clicked while the button is down, and where the mouse went from there
        t_vec2 held_at;
        t_id widget_seen = 0;                           // the one in a cell that the keyboard was on
        int widget_at = -1, widget_next = -1;           // which one of its row that is, and will be
    };

    class t_table : t_remembered {
    public:
        t_table_result build(const char* label, const t_table_source& source, const t_table_options& options);
        void rest(); // when it wasn't built for a while
        float below() const { return columns.width() > view ? style::scrollbar::width : 0.f; } // the bar there takes up
    private:
        using t_one = t_shown_columns::t_one;

        // the rows, and what's picked of them
        t_id id_of(int row) const;
        bool is_picked(int row) const { return options->picked.one ? *options->picked.one == row : options->picked.many && options->picked.many->has(row); }
        void pick_others(int row, const t_picked_rows& rows);
        void drop_gone();
        void follow_rows();
        void note_rows();
        void arrange();
        void show(int position);
        void pick(int position, bool toggle, bool range);
        void take_keys();
        void copy();
        void take_clicks();

        // the columns
        const t_table_column& column_of(const t_one& one) const { return source->column(source->columns, one.column); }
        t_id id_of_name(const t_one& one) const { return hash_of(one.name, id); }
        int next_to(int column, int way) const;
        float widest_of(const t_one& one, int samples);
        void place_columns();
        void take_wheel(const t_rect& rect);
        void show(const t_one& one);
        void sort_by(const t_one& one);
        void columns_menu(const t_rect& rect);
        void show_cut();

        // how it looks
        float edges(const t_rect& rect);
        void names(const t_rect& rect);
        bool name(const t_one& one, const t_rect& rect);
        void body(const t_rect& rect);
        void row(int position, const t_rect& rect, bool shows);
        void text(t_one& one, const t_rect& cell, bool over);
        void widgets_in(t_one& one, int row, const t_rect& cell, bool shows);
        void drag_over(core::t_surface* surface, double top);
        void bar_below(const t_rect& rect);
        void nothing(const t_rect& rect);

        // in this frame
        const t_table_source* source = nullptr;
        const t_table_options* options = nullptr;
        t_table_result result;
        t_id id = 0, body_id = 0;
        float line = 0.f, side = 0.f, row_height = 0.f, view = 0.f; // of a text, the room next to it in a cell, and as much of a row as shows
        const t_table_get* key = nullptr; // what tells rows apart
        int rows_before = 0;              // so many the app had the last time
        int stop = -1;                    // the position of the row that tab stops at
        int clicked = -1, clicked_right = -1, let_go_of = -1, asked = -1, typed_in = -1; // positions. asked: a reader wants it picked, typed_in: the keyboard is on a widget in there
        t_table_value value;
        struct { std::string text; t_rect rect; core::t_surface* surface; } cut; // the text under the mouse, when there's no room for all of it
        t_rect name_rect;                 // of the column's name that tab stops at
        std::vector<int> find_in;

        t_shown_rows rows;
        double seen = 0.0; // when it was built last, below 0 once it rests
    };
}
static std::unordered_map<t_id, t_table> tables;

static std::string_view name_of(const t_table_column& column) { return { column.name, (size_t)(render::text::label_end(column.name) - column.name) }; }
static const std::string& called(const t_table_column& column, int number) { // in the menu and for readers, one without a name too
    static std::string out;
    out = name_of(column);
    if (out.empty()) {
        char text[64];
        snprintf(text, sizeof(text), table_words.column, number);
        out = text;
    }
    return out;
}
static float align_of(const t_table_column& column) {
    return column.align >= 0.f ? column.align : column.show.kind == t_table_value::number ? 1.f : column.show.kind == t_table_value::flag ? 0.5f : 0.f;
}
static float width_of(std::string_view text) { return render::text::size(text.data(), text.data() + text.size()).x; }
static std::string_view first_line(std::string_view text) { return text.substr(0, text.find('\n')); }
static float row_height_of(const t_table_source& source, const t_table_options& options) {
    if (options.row_height > 0.f)
        return larger(rounded(options.row_height * style::scale), 1.f);
    bool widgets = false;
    for (int i = 0; i < source.column_count; i++)
        widgets |= source.column(source.columns, i).show.kind == t_table_value::nothing;
    return larger(whole(core::font_size() * 1.9f), widgets ? whole(core::frame_height() + 4.f * style::scale) : 0.f);
}
static float height_of(const t_table_source& source, const t_table_options& options, float row_height, float bar) { // with the names. bar: of the scrollbar below
    const auto of = [&](int rows) { return row_height * (float)(rows + 1) + bar; };
    if (options.max_rows > 0)
        return of(clamp(source.count, options.empty ? 2 : 1, larger(options.max_rows, 2)));
    return larger(whole((options.height > 0.f ? 0.f : core::room().y) + options.height * style::scale), of(3));
}

// rows

void t_picked_rows::set(int row, bool on) {
    if (row < 0 || has(row) == on)
        return;
    if ((size_t)row / 64 >= bits.size())
        bits.resize((size_t)row / 64 + 1);
    bits[row / 64] ^= 1ull << (row % 64);
    many += on ? 1 : -1;
}

int t_picked_rows::last() const {
    for (size_t i = bits.size(); i-- > 0;)
        if (bits[i])
            return (int)i * 64 + 63 - std::countl_zero(bits[i]);
    return -1;
}

std::vector<int> t_picked_rows::all() const {
    std::vector<int> out;
    out.reserve(many);
    for (size_t i = 0; i < bits.size(); i++)
        for (uint64_t left = bits[i]; left; left &= left - 1)
            out.push_back((int)i * 64 + std::countr_zero(left));
    return out;
}

bool t_picked_rows::operator==(const t_picked_rows& other) const { // with as many in the part that both have there are none behind it
    return many == other.many && std::equal(bits.begin(), bits.begin() + smaller(bits.size(), other.bits.size()), other.bits.begin());
}

t_id t_table::id_of(int row) const {
    if (!key)
        return hash_of(row, body_id);
    static t_table_value own;
    source->get(source->rows, row, *key, &own);
    if (own.kind == t_table_value::text)
        return hash_bytes(own.shown.data(), own.shown.size(), body_id);
    return hash_of(own.type >= t_table_value::single_precision ? std::bit_cast<int64_t>(own.fraction) : own.integer, body_id);
}

void t_table::pick_others(int row, const t_picked_rows& rows) { // it's only a change when there are more or less of them
    if (int* const one = options->picked.one)
        result.changed |= (std::exchange(*one, row) >= 0) != (row >= 0);
    if (t_picked_rows* const many = options->picked.many)
        result.changed |= std::exchange(*many, rows).count() != rows.count();
    picked_one = row, picked_many = rows;
}

void t_table::drop_gone() { // a row that the app doesn't have isn't picked, it could be asked for
    const int count = larger(source->count, 0);
    const int one = options->picked.one ? *options->picked.one : -1;
    const t_picked_rows* const many = options->picked.many;
    if (one < count && (!many || many->count() == 0 || many->last() < count))
        return;
    t_picked_rows left;
    if (many)
        for (const int row : many->all())
            left.set(row, row < count);
    pick_others(one < count ? one : -1, left);
}

void t_table::follow_rows() { // to where they are now
    const int count = larger(source->count, 0), picks = larger((int)known.size() - others, 0);
    const bool told = options->version != 0 && options->version == version && count == count_was; // that nothing changed
    version = options->version;
    if (count == 0) { // they may be on their way, then the same ones are picked again
        taken_back |= key && ((options->picked.one && *options->picked.one >= 0) || (options->picked.many && options->picked.many->count() > 0));
        return;
    }
    if (!key && current >= count) { // where they are is all that tells them apart
        const bool keyboard = core::has_keyboard(id_of(current));
        current = count - 1;
        rows_moved = true;
        if (keyboard)
            core::focus(id_of(current));
    }
    if (!key || known.empty() || told)
        return;

    const auto moved = [&](const t_known& it) { return it.row >= count || (it.row >= 0 && id_of(it.row) != it.id); };
    bool any = false;
    for (int i = 0; i < others + (version != 0 ? picks : smaller(picks, 1000)) && !any; i++) {
        looked_at = picks > 0 ? (looked_at + 1) % picks : 0;
        any = moved(known[i < others ? i : others + looked_at]);
    }
    if (!any && !taken_back)
        return;
    const bool keyboard = core::has_keyboard(known[the_current].id), went = rows.moved() && !taken_back;
    if (went)
        for (t_known& it : known)
            if (const int row = rows.went(*source, key, it.row); row != t_shown_rows::nobody_knows)
                it.row = row;
    constexpr int not_found = -2;
    std::unordered_map<t_id, int> at; // where they are now
    uint64_t some[512] = {}; // a bit for what each of their ids ends with, so for most of the others that's all it takes
    int from = -1;
    for (const t_known& it : known)
        if (moved(it)) {
            at[it.id] = not_found;
            some[it.id / 64 % 512] |= 1ull << (it.id % 64);
            from = from < 0 ? smaller(it.row, count - 1) : from;
        }
    size_t left = at.size();
    const auto now_at = [&](const t_known& it) {
        const auto found = at.find(it.id);
        return found != at.end() ? found->second : it.row;
    };
    const auto leave_out_gone = [&] { // the ones between two that are next to each other now, when there are as many less
        const t_known before = known[the_previous], after = known[the_next];
        const int end = after.row >= 0 ? after.row : count_was;
        if (count_was - count < end - before.row - 1 || (after.row >= 0 ? now_at(after) : count) != (before.row >= 0 ? now_at(before) : -1) + 1)
            return;
        for (t_known& it : known)
            if (it.row > before.row && it.row < end) {
                it.row = -1;
                left -= at.erase(it.id);
            }
    };
    leave_out_gone();
    for (int away = 0; left > 0 && away < count; away++) // mostly there are some more before them now, or less
        for (const int row : { from - away, from + away }) {
            const t_id one = row >= 0 && row < count ? id_of(row) : 0;
            if (!(some[one / 64 % 512] >> (one % 64) & 1))
                continue;
            if (const auto it = at.find(one); it != at.end() && it->second == not_found) {
                it->second = row;
                left--;
                if (one == known[the_previous].id || one == known[the_next].id)
                    leave_out_gone();
            }
        }
    for (t_known& it : known)
        if (it.row >= 0)
            it.row = larger(now_at(it), -1);
    rows_moved = true;
    first_was = known[the_first].row;
    anchor = known[the_anchor].row;
    took_over = current >= 0 && known[the_current].row < 0;
    if (std::all_of(known.begin(), known.end(), [](const t_known& it) { return it.row < 0; })) { // none of them is left, so that's something else now
        current = -1;
        to_top = true;
        columns.forget_sizes();
    }
    else if (current >= 0) {
        const auto left = std::find_if(known.begin(), known.begin() + the_anchor, [](const t_known& it) { return it.row >= 0; });
        current = left != known.begin() + the_anchor ? left->row : smaller(current, count - 1);
    }
    if (keyboard && known[the_current].row < 0)
        core::focus(id_of(larger(current, 0)));
    const t_table_picks& picked = options->picked;
    if (picks > 0 && (picked.one ? *picked.one == picked_one : picked.many && *picked.many == picked_many)) { // otherwise the app picked others, of the rows it has now
        t_picked_rows now;
        if (picked.many && !only_some)
            for (int i = others; i < (int)known.size(); i++)
                now.set(known[i].row);
        else if (picked.many && went)
            for (const int row : picked_many.all())
                now.set(rows.went(*source, key, row));
        pick_others(picked.one ? known[others].row : -1, now);
    }
    taken_back = false;
    known.clear();
}

void t_table::note_rows() { // which ones they are, for the next frame
    const t_table_picks& picked = options->picked;
    const bool same = !known.empty() && (!picked.one || picked_one == *picked.one) && (!picked.many || picked_many == *picked.many);
    if (picked.one)
        picked_one = *picked.one;
    if (!same && picked.many)
        picked_many = *picked.many;
    count_was = source->count;
    if (source->count <= 0)
        return;
    first_was = first_shown < rows.count() ? rows[first_shown] : -1;
    if (!key)
        return;
    const auto note = [&](int row) { return row >= 0 && row < source->count ? t_known{ row, id_of(row) } : t_known{}; };
    const auto beside = [&](int way) { // the current one, when it's gone with the ones that are picked
        for (int at = position + way, i = 0; position >= 0 && at >= 0 && at < rows.count() && i < 1000; at += way, i++)
            if (!is_picked(rows[at]))
                return rows[at];
        return -1;
    };
    known.resize(same ? known.size() : (size_t)others);
    known[the_current] = note(current);
    known[the_next] = note(beside(1));
    known[the_previous] = note(beside(-1));
    known[the_anchor] = note(anchor);
    known[the_first] = note(first_was);
    known[the_last] = note(last_shown > 0 && last_shown <= rows.count() ? rows[last_shown - 1] : -1);
    if (same)
        return;
    if (picked.one && *picked.one >= 0)
        known.push_back(note(*picked.one));
    if (!picked.many)
        return;
    const std::vector<int> all = picked.many->all();
    only_some = all.size() > followed_most; // enough to see that they moved, then none is picked
    for (size_t i = 0; i < all.size(); i += only_some ? all.size() / 10000 : 1)
        known.push_back(note(all[all.size() - 1 - i]));
}

void t_table::arrange() {
    const t_one* const sorted = options->order ? nullptr : columns.sorted();
    find_in.clear();
    if (!options->find.empty())
        for (const t_one& one : columns.all)
            if (!one.hidden)
                find_in.push_back(one.column);
    std::sort(find_in.begin(), find_in.end());
    if (found_last != options->find) {
        found_last = options->find;
        to_top = !found_last.empty();
    }
    core::t_surface* const surface = core::find(body_id);
    if (surface && source->count == 0 && rows_before > 0)
        scrolled_before = surface->scroll_target;
    const double back_to = rows_before == 0 && source->count > 0 ? std::exchange(scrolled_before, 0.0) : 0.0;
    if (!core::trial || source->count != rows_before) // a frame that nobody sees shows what's there already
        rows.update(*source, { .by = sorted ? sorted->column : -1, .down = columns.down, .find = options->find, .find_in = &find_in, .key = key });

    if (arranged != rows.arrangement() || rows_moved || back_to > 0.0) {
        // what the user looks at stays where it is on the screen when others go in front of it: the row that the keys are on, or the first one that shows
        const bool sees_current = position >= first_shown && position < last_shown && !took_over;
        const int before = sees_current ? position : first_shown;
        position = rows.position_of(current);
        const int now = sees_current ? position : rows.position_of(first_was);
        double by = 0.0;
        if (surface && to_top)
            by = -surface->scroll_target;
        else if (surface && back_to > 0.0)
            by = back_to - surface->scroll_target;
        else if (surface && now >= 0 && (sees_current || surface->scroll_target > 0.0))
            by = (double)(now - before) * row_height;
        if (by != 0.0) {
            surface->scroll_target += by;
            surface->scroll_eased = to_top ? surface->scroll_target : surface->scroll_eased + by;
            ui::animate();
        }
        arranged = rows.arrangement();
        rows_moved = to_top = took_over = false;
    }

    int goes_to = -1;
    if (options->picked.one && *options->picked.one != picked_one) // the app picked another one
        goes_to = *options->picked.one;
    if (options->picked.many && options->picked.many->count() == 1 && !(*options->picked.many == picked_many))
        goes_to = options->picked.many->all()[0];
    to_show |= goes_to >= 0;
    if (goes_to < 0 && position < 0 && stop_row >= 0 && stop_row < source->count && core::has_keyboard(id_of(stop_row))) // tab went to the first one that shows
        goes_to = stop_row;
    if (goes_to >= 0) {
        current = anchor = goes_to;
        position = rows.position_of(current);
    }
}

void t_table::show(int at) { // with as much around it as core has around what the keyboard goes to, so that one stays there
    core::t_surface* const surface = core::find(body_id);
    if (!surface || at < 0)
        return;
    const double height = surface->size.y, room = larger(whole(row_height * 0.5f), whole(style::general::spacing.y + 4.f * style::scale)), top = (double)at * row_height;
    const double most = larger((double)rows.count() * row_height - height, 0.0), before = surface->scroll_target;
    const double to = clamp(clamp(before, top + row_height + room - height, larger(top - room, top + row_height + room - height)), 0.0, most);
    if (to == before)
        return;
    surface->scroll_target = to;
    surface->scroll_eased = clamp(surface->scroll_eased, to - height, to + height); // not through all of it
    ui::animate();
}

void t_table::pick(int at, bool toggle, bool range) {
    const int row = rows[at];
    if (int* const one = options->picked.one) {
        const int now = toggle && *one == row ? -1 : row;
        result.changed |= std::exchange(*one, now) != now;
    }
    if (t_picked_rows* const many = options->picked.many) {
        const t_picked_rows before = *many;
        const int from = range ? rows.position_of(anchor) : -1;
        const bool on = !toggle || from >= 0 || !many->has(row);
        if (!toggle)
            many->clear();
        for (int i = from < 0 ? at : smaller(from, at); i <= larger(from, at); i++)
            many->set(rows[i], on);
        result.changed |= !(before == *many);
        if (from < 0)
            anchor = row;
    }
    current = row;
    position = at;
}

void t_table::take_keys() {
    const int last = rows.count() - 1;
    if (core::trial || last < 0 || !input::focused())
        return;
    const bool from_box = core::typing() && core::typed_into == options->find.data(); // what's found is gone through from the text box, the keyboard stays there
    const t_id at = position >= 0 ? id_of(current) : 0;
    if (!from_box && !core::has_keyboard(at))
        return;
    const auto pressed_now = [&](int key) { return from_box ? input::key_pressed(key) : core::focus_key(at, key, false); };
    const bool control = input::key_down(keys::control), shift = input::key_down(keys::shift);
    const core::t_surface* const surface = core::find(body_id);
    const int page = larger(surface ? (int)(surface->size.y / row_height) - 1 : 1, 1);
    int to = position;
    for (const auto& [key, by] : { std::pair(keys::up, -1), std::pair(keys::down, 1), std::pair(keys::page_up, -page), std::pair(keys::page_down, page) })
        if (pressed_now(key))
            to += by;
    if (from_box) { // it has the other keys
        if (const bool enter = input::key_pressed(keys::enter, false); to != position || enter) {
            const int row = clamp(to, 0, last);
            if (row != position || !is_picked(current))
                pick(row, false, shift && !enter);
            if (to != position || !enter)
                accessibility::announce_item(id_of(current));
            show(row);
            if (enter)
                result.opened = current;
        }
        return;
    }
    if (pressed_now(keys::home)) to = 0;
    if (pressed_now(keys::end)) to = last;
    to = clamp(to, 0, last);
    if (to != position) {
        if (control && !shift)
            current = rows[to], position = to;
        else
            pick(to, control, shift);
        core::focus(id_of(current));
        show(to);
    }
    if (columns.width() > view)
        for (const int key : { keys::left, keys::right })
            if (pressed_now(key))
                sideways_to += key == keys::left ? -line * 5.f : line * 5.f;
    if (pressed_now(keys::space) && input::key_pressed(keys::space, false))
        pick(position, control, shift);
    if (pressed_now(keys::enter) && input::key_pressed(keys::enter, false)) {
        if (!is_picked(current))
            pick(position, false, false);
        result.opened = current;
    }
    if (options->picked.many && input::shortcut("Ctrl+A")) {
        t_picked_rows& many = *options->picked.many;
        const int before = many.count();
        for (int i = 0; i <= last; i++)
            many.set(rows[i]);
        result.changed |= many.count() != before;
    }
    if (input::shortcut("Ctrl+C"))
        copy();
}

void t_table::copy() { // a line for each picked row with tabs between what's in it, spreadsheets take that
    std::string all;
    const bool none = options->picked.one ? *options->picked.one < 0 : !options->picked.many || options->picked.many->count() == 0;
    for (int i = 0; i < rows.count(); i++) {
        if (none ? i != position : !is_picked(rows[i]))
            continue;
        bool first = true;
        for (const t_one& one : columns.all) {
            const t_table_column& column = column_of(one);
            const t_table_get& get = column.show.kind != t_table_value::nothing ? column.show : column.by;
            if (one.hidden || !get)
                continue;
            source->get(source->rows, rows[i], get, &value);
            all.append(std::exchange(first, false) ? 0 : 1, '\t');
            const size_t from = all.size();
            all += value.kind == t_table_value::flag ? value.integer ? "TRUE" : "FALSE" : text_of(&value, column);
            std::replace_if(all.begin() + (ptrdiff_t)from, all.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
        }
        all += '\n';
    }
    if (!all.empty()) {
        all.pop_back();
        platform::set_clipboard(all);
    }
}

void t_table::take_clicks() {
    const bool control = input::key_down(keys::control), shift = input::key_down(keys::shift);
    if (clicked >= 0) {
        clicks = input::mouse_clicks(input::left) > 1 && clicked == position ? clicks + 1 : 1;
        pick(clicked, control, shift);
        held = held_over = clicked;
        held_at = input::mouse_pos();
    }
    if (let_go_of >= 0 && clicks == 2)
        result.opened = rows[let_go_of];
    if (clicked_right >= 0 && !is_picked(rows[clicked_right])) // the menu is about it
        pick(clicked_right, false, false);
    else if (clicked_right >= 0)
        current = rows[clicked_right], position = clicked_right;
    if (asked >= 0)
        pick(asked, accessibility::given_more(id_of(rows[asked])), false);
    if (typed_in >= 0)
        current = rows[typed_in], position = typed_in;
    if (clicked >= 0 || clicked_right >= 0 || asked >= 0)
        ui::animate(); // some of them were drawn before that
}

// columns

int t_table::next_to(int column, int way) const { // the next one that shows, -1 when there's none
    for (column += way; column >= 0 && column < (int)columns.all.size(); column += way)
        if (!columns.all[column].hidden)
            return column;
    return -1;
}

float t_table::widest_of(const t_one& one, int samples) { // of some rows from everywhere
    const t_table_column& column = column_of(one);
    const int all = rows.count(), count = smaller(all, samples);
    float widest = 0.f;
    for (int i = 0; i < count; i++) {
        const int row = rows[count > 1 ? (int)((int64_t)i * (all - 1) / (count - 1)) : 0];
        if (column.show.kind == t_table_value::nothing) {
            core::begin_measure();
            const core::t_cell_before before = core::begin_cell(t_rect(core::cursor(), core::cursor() + t_vec2(view, row_height)), false);
            source->get(source->rows, row, column.show, &value);
            widest = larger(widest, core::end_cell(before).x);
            core::end_measure();
            continue;
        }
        source->get(source->rows, row, column.show, &value);
        widest = larger(widest, value.kind == t_table_value::flag ? line : width_of(first_line(text_of(&value, column))) + (value.icon ? whole(line * 1.4f) : 0.f));
    }
    return ceilf(widest) + side * 2.f;
}

void t_table::place_columns() {
    for (t_one& one : columns.all) {
        if (one.hidden || one.measured || !columns.fits(*source, one) || core::trial)
            continue;
        const t_table_column& column = column_of(one);
        one.widest = larger(widest_of(one, column.show.kind == t_table_value::nothing ? 10 : 100), width_of(name_of(column)) + whole(line) + side * 2.f);
        one.measured = rows.count() > 0;
    }
    columns.place(*source, view);
    if (core::trial)
        return;
    sideways_to = clamp(sideways_to, 0.f, larger(columns.width() - view, 0.f));
    sideways = clamp(sideways_to - animations::functions::calc_smooth(sideways_to - sideways, 0.f, style::general::scroll_speed), 0.f, larger(columns.width() - view, 0.f));
}

void t_table::take_wheel(const t_rect& rect) { // before the names are drawn, they go along with the rows
    const float notches = columns.width() > view ? core::wheel_to_side(rect, body_id) : 0.f;
    if (notches == 0.f)
        return;
    const float to = clamp(sideways_to - core::wheel_step(view) * notches, 0.f, columns.width() - view);
    if (input::wheel_is_exact()) {
        sideways = to;
        if (to == sideways_to && input::wheel() == 0.f)
            input::stop_wheel();
    }
    sideways_to = to;
    ui::animate();
}

void t_table::show(const t_one& one) {
    sideways_to = clamp(sideways_to, one.right - view, larger(one.left, one.right - view));
    ui::animate();
}

void t_table::sort_by(const t_one& one) {
    const t_table_column& column = column_of(one);
    const t_table_value::e_kind kind = (column.by ? column.by : column.show).kind;
    if (!column.sorts || kind == t_table_value::nothing)
        return;
    const bool first = kind != t_table_value::text; // the largest number and the newest come first, texts begin with a
    if (columns.sorted() != &one)
        columns.sort_by(one.name, first);
    else if (columns.down == first)
        columns.sort_by(one.name, !first);
    else
        columns.sort_by(0, false);
    columns.changed = result.ordered = true;
    to_top = position < first_shown || position >= last_shown; // otherwise the one that the user is at stays where it is
}

void t_table::columns_menu(const t_rect& rect) { // which ones show
    const t_id at = hash_of(name_at, id);
    core::last = { at, core::has_keyboard(at) && !input::mouse_clicked(input::right) ? name_rect : rect, core::surface(), true };
    if (!menu::context("##columns"))
        return;
    const auto showing = std::count_if(columns.all.begin(), columns.all.end(), [](const t_one& one) { return !one.hidden; });
    for (t_one& one : columns.all) {
        core::push_id(one.column);
        if (menu::item(called(column_of(one), one.column + 1).c_str(), nullptr, !one.hidden, one.hidden || showing > 1)) {
            one.hidden = !one.hidden;
            columns.changed = true;
        }
        core::pop_id();
    }
    menu::separator();
    if (menu::item(table_words.reset)) {
        columns.reset(*source);
        columns.changed = result.ordered = true;
    }
    menu::end();
}

// how it looks

static void draw(t_vec2 pos, t_rgba color, std::string_view text) { render::text::draw(core::drawlist(), whole(pos), color, text.data(), text.data() + text.size()); }

static void behind(const t_rect& rect, t_id id, const t_color& color, bool eases_in) { // most rows have nothing there and cost nothing
    const t_id key = animations::key("render_frame_animated", id);
    const bool there = animations::values.contains(key);
    if (color.value.w <= 0.f && !there)
        return;
    if (!there && eases_in)
        animations::set(key, t_vec4(color.value.x, color.value.y, color.value.z, 0.f));
    render_frame_animated(id, rect.min, rect.max, color, (float)style::general::rounding * 0.5f);
}

bool t_table::name(const t_one& one, const t_rect& rect) { // of a column, with an arrow when the rows are sorted by it. false when there's no room for all of it
    const style::t_look::t_table& look = style::themes::active.table;
    const t_table_column& column = column_of(one);
    const float align = align_of(column), radius = line * 0.22f, arrow = columns.sorted() == &one ? radius * 5.f : 0.f;
    const std::string_view all = name_of(column), fits = render::text::fitting(all, rect.width() - side * 2.f - arrow);
    const float width = width_of(fits), room = rect.width() - side * 2.f - width, x = rect.min.x + side + whole(room * align);
    draw(t_vec2(x, rect.center().y - line * 0.5f), look.name, fits);
    if (arrow <= 0.f || room < arrow)
        return fits == all;
    const t_vec2 center(align > 0.5f ? x - radius * 3.f : x + width + radius * 3.f, rect.center().y);
    if (columns.down)
        render::arrow(core::drawlist(), center, radius, look.name);
    else
        core::drawlist()->fill_triangle(center + t_vec2(0.f, -radius * 0.75f), center + t_vec2(radius * 0.866f, radius * 0.75f), center + t_vec2(-radius * 0.866f, radius * 0.75f), look.name);
    return fits == all;
}

float t_table::edges(const t_rect& rect) { // where a column ends the mouse pulls at it. the one that it's at, -1 for none
    const float x = rect.min.x - rounded(sideways), mouse = input::mouse_pos().x, reach = rounded(4.f * style::scale);
    float pulled = -1.f;
    for (t_one& one : columns.all) {
        const t_id edge = hash("##edge", id_of_name(one));
        const float at = x + one.right;
        if (one.hidden || ((at < rect.min.x || at > rect.max.x + reach) && core::active() != edge))
            continue;
        const t_rect around(at - reach, rect.min.y, at + reach, rect.max.y);
        core::add(around, edge, core::item_no_focus);
        bool hovered = false, held_now = false;
        core::button(around, edge, &hovered, &held_now, core::item_no_focus | core::item_moves);
        if (core::activated(edge)) {
            grabbed = mouse - (one.right - one.left);
            pressed_at = mouse;
            dragging = false;
            if (input::mouse_clicks(input::left) == 2) { // as wide as what's in it
                one.width = widest_of(one, 1000) / style::scale;
                columns.changed = true;
            }
        }
        dragging |= held_now && mouse != pressed_at;
        if (held_now && dragging && !core::trial) {
            one.width = larger(mouse - grabbed, line * 2.f) / style::scale;
            columns.changed = true;
        }
        if (hovered || held_now) {
            ui::cursor = ui::cursor_resize_x;
            pulled = one.left + (one.width > 0.f ? rounded(one.width * style::scale) : one.right - one.left);
        }
    }
    if (pulled >= 0.f && columns.changed)
        columns.place(*source, view);
    return pulled;
}

void t_table::names(const t_rect& rect) {
    const style::t_look::t_table& look = style::themes::active.table;
    t_drawlist* const drawlist = core::drawlist();
    drawlist->push_clip(rect.min, rect.max);
    const float pulled = edges(rect); // they're over the names

    const t_one* first = nullptr;
    bool there = false;
    for (const t_one& one : columns.all)
        if (!one.hidden) {
            first = first ? first : &one;
            there |= one.name == name_at;
        }
    if (first && !there)
        name_at = first->name;

    const float x = rect.min.x - rounded(sideways), mouse = input::mouse_pos().x, thickness = larger(rounded(style::scale), 1.f);
    int moved = -1, from = -1, to = -1, sorts = -1;
    const auto place_of = [&](const t_one& one) { return t_rect(x + one.left, rect.min.y, x + one.right, rect.max.y); };
    for (int i = 0; i < (int)columns.all.size(); i++) {
        t_one& one = columns.all[i];
        const t_rect all = place_of(one);
        const bool in_view = all.overlaps(rect);
        if (one.hidden || (!in_view && one.name != name_at && !accessibility::active))
            continue;
        const t_table_column& column = column_of(one);
        const bool sorted = columns.sorted() == &one;
        const t_id at = id_of_name(one);
        t_rect shown = all;
        shown.clip_inside(rect);
        const style::scoped passed(core::passed_over, one.name != name_at);
        const bool visible = core::add(shown, at) && in_view;
        const int described = accessibility::described();
        accessibility::item(e_role::column, called(column, one.column + 1).c_str(), { .value = !sorted ? nullptr : columns.down ? accessibility::words.descending : accessibility::words.ascending,
            .state = in_view ? 0u : accessibility::state_hidden });
        if (accessibility::wanted_in_view(described))
            show(one);
        if (one.name == name_at)
            name_rect = shown;
        if (core::has_keyboard(at)) {
            name_at = one.name;
            for (const int key : { keys::left, keys::right }) {
                if (!core::focus_key(at, key, false))
                    continue;
                const int way = key == keys::left ? -1 : 1, next = next_to(i, way);
                if (input::key_down(keys::shift)) {
                    one.width = larger((one.right - one.left) + line * (float)way, line * 2.f) / style::scale;
                    columns.changed = true;
                    ui::animate();
                }
                else if (next >= 0 && input::key_down(keys::control))
                    from = i, to = next;
                else if (next >= 0) {
                    name_at = columns.all[next].name;
                    core::focus(id_of_name(columns.all[next]));
                    show(columns.all[next]);
                }
            }
        }
        if (!visible)
            continue;
        bool hovered = false, held_now = false;
        const bool pressed = core::button(shown, at, &hovered, &held_now, core::item_moves);
        if (core::activated(at)) {
            grabbed = mouse - all.min.x;
            pressed_at = mouse;
            dragging = false;
        }
        dragging |= held_now && fabsf(mouse - pressed_at) > 4.f * style::scale;
        if (pressed && !dragging)
            sorts = i;
        if (held_now && dragging && !core::trial) {
            moved = i;
            continue;
        }
        behind(all, at, column.sorts ? look.column.get(hovered, held_now) : look.column.idle, hovered);
        if (!name(one, all) && hovered)
            cut = { std::string(name_of(column)), shown, core::surface() };
        if (all.max.x < rect.max.x) // behind the last one there's the scrollbar
            drawlist->fill_rect(t_vec2(all.max.x - thickness, whole(lerp(all.min.y, all.max.y, 0.25f))), t_vec2(all.max.x, whole(lerp(all.min.y, all.max.y, 0.75f))), look.line);
    }
    drawlist->fill_rect(t_vec2(rect.min.x, rect.max.y - thickness), rect.max, look.line);
    if (pulled >= 0.f)
        drawlist->fill_rect(t_vec2(x + pulled - thickness, rect.min.y), t_vec2(x + pulled + thickness, rect.max.y), look.edge);
    if (moved >= 0) { // one that's dragged goes along with the mouse, and takes a place once it's over the middle of what's there
        const t_one& one = columns.all[moved];
        const float width = one.right - one.left, left = mouse - grabbed;
        const t_rect floating(left, rect.min.y, left + width, rect.max.y);
        drawlist->fill_rect(floating.min, floating.max, look.column_moved, (float)style::general::rounding * 0.5f);
        name(one, floating);
        const int before = next_to(moved, -1), after = next_to(moved, 1);
        if (before >= 0 && left < place_of(columns.all[before]).center().x)
            from = moved, to = before;
        else if (after >= 0 && left + width > place_of(columns.all[after]).center().x)
            from = moved, to = after;
        if (const float out = smaller(mouse - rect.min.x, 0.f) + larger(mouse - rect.max.x, 0.f); out != 0.f && columns.width() > view) { // others come into view
            sideways_to += out * 10.f * animations::delta_time;
            ui::animate();
        }
    }
    drawlist->pop_clip();
    if (sorts >= 0)
        sort_by(columns.all[sorts]);
    if (from >= 0) {
        columns.move(from, to);
        columns.changed = true;
        ui::animate();
    }
}

void t_table::text(t_one& one, const t_rect& cell, bool over) {
    const style::t_look::t_table& look = style::themes::active.table;
    const t_table_column& column = column_of(one);
    const float align = align_of(column), middle = cell.center().y;
    if (value.kind == t_table_value::flag) {
        const float size = line * 0.7f, x = whole(cell.min.x + side + (cell.width() - side * 2.f - line) * align);
        const t_vec2 center(x + line * 0.5f, middle);
        if (value.integer == 0 || render::icon(core::drawlist(), style::themes::active.icons.check, center, line, look.check))
            return;
        const core::from_left as_it_is(x, x + line);
        render::check_mark(core::drawlist(), whole(center - t_vec2(size, size) * 0.5f), size, look.check);
        return;
    }
    const std::string_view all = first_line(text_of(&value, column));
    const float before = value.icon ? whole(line * 1.4f) : 0.f, room = cell.width() - side * 2.f - before;
    float width = width_of(all);
    if (const float needed = width + before + side * 2.f; needed > one.widest && !core::trial) {
        one.widest = needed;
        if (columns.fits(*source, one))
            ui::animate();
    }
    std::string_view fits = all;
    if (width > room) {
        fits = render::text::fitting(all, room);
        width = width_of(fits);
        if (over && cell.contains(input::mouse_pos()))
            cut = { std::string(all), cell, core::surface() };
    }
    const float x = cell.min.x + side + whole((room - width) * align);
    const t_rgba color = value.colored ? value.color : column.faint ? look.faint : look.text;
    if (value.icon)
        render::icon(core::drawlist(), value.icon, t_vec2(x + line * 0.5f, middle), line, color);
    draw(t_vec2(x + before, middle - line * 0.5f), color, fits);
}

void t_table::widgets_in(t_one& one, int row, const t_rect& cell, bool shows) {
    core::t_surface* const surface = core::surface();
    t_rect inside = cell;
    inside.expand(t_vec2(-side, 0.f));
    const auto fill = [&] {
        const core::t_cell_before before = core::begin_cell(inside, true);
        core::push_id((int)id_of(row));
        core::push_id((int)one.name);
        source->get(source->rows, row, column_of(one).show, &value);
        core::pop_id();
        core::pop_id();
        return core::end_cell(before);
    };
    if (one.tallest <= 0.f) {
        core::begin_measure();
        one.tallest = fill().y;
        core::end_measure();
    }
    inside.min.y += whole((row_height - one.tallest) * 0.5f);
    const t_rect clip = surface->clip;
    if (!shows) // the keyboard is in there
        surface->clip = t_rect();
    if (!shows || one.cut)
        surface->drawlist.push_clip(shows ? cell.min : t_vec2(), shows ? cell.max : t_vec2(), true);
    const t_vec2 size = fill();
    if (!shows || one.cut)
        surface->drawlist.pop_clip();
    surface->clip = clip;
    if (core::trial)
        return;
    if (const bool wider = size.x > inside.width() + 0.5f; size.y > one.tallest || (wider && !one.cut)) {
        one.tallest = larger(one.tallest, size.y);
        one.cut |= wider;
        ui::animate();
    }
}

void t_table::row(int at, const t_rect& rect, bool shows) {
    const style::t_look::t_table& look = style::themes::active.table;
    const int index = rows[at];
    const t_id row_id = id_of(index);
    const bool picked = is_picked(index), stops = at == stop, described = accessibility::active;
    const style::scoped passed(core::passed_over, !stops); // widgets in the other ones too
    const bool visible = core::add(rect, row_id) && shows, over = visible && core::hoverable(rect, 0);
    accessibility::item(e_role::table_row, nullptr, { .state = picked ? accessibility::state_picked : 0u, .position = at + 1, .count = rows.count() });
    accessibility::begin_last();
    if (visible) {
        if (at % 2)
            core::drawlist()->fill_rect(rect.min, rect.max, look.stripe);
        const core::t_surface* const surface = core::surface();
        const bool rests = surface->scroll_target == surface->scroll_eased; // rows that go by under the mouse don't light up
        behind(rect, row_id, picked ? look.row_picked : look.row.get(over && rests, core::active() == row_id), over && rests);
    }

    const int from = core::item_count();
    const float x = rect.min.x - rounded(sideways);
    for (t_one& one : columns.all) {
        const t_table_column& column = column_of(one);
        const t_rect cell(x + one.left, rect.min.y, x + one.right, rect.max.y);
        const bool in_view = visible && cell.min.x < rect.max.x && cell.max.x > rect.min.x;
        if (one.hidden || (!in_view && !described && !stops))
            continue;
        const int before = core::item_count(), first_described = accessibility::described();
        if (column.show.kind == t_table_value::nothing) {
            accessibility::begin(hash_of(one.name, row_id), e_role::cell, nullptr, { .help = column.name });
            widgets_in(one, index, cell, in_view);
            accessibility::end();
        }
        else if (in_view || described) {
            source->get(source->rows, index, column.show, &value);
            if (described) {
                static std::string said;
                said = value.kind != t_table_value::flag ? text_of(&value, column) : value.integer ? std::string_view(column.name, render::text::label_end(column.name) - column.name) : std::string_view();
                core::add(cell, 0);
                accessibility::item(e_role::cell, "", { .help = column.name });
                accessibility::name(said.c_str());
            }
            if (in_view)
                text(one, cell, over);
        }
        if (accessibility::wanted_in_view(first_described))
            show(one);
        for (int i = before; i < core::item_count(); i++)
            if (!core::trial && core::has_keyboard(core::item_at(i))) {
                typed_in = at;
                widget_at = i - from;
                if (std::exchange(widget_seen, core::item_at(i)) != core::item_at(i))
                    show(one);
            }
    }
    accessibility::end();
    if (widget_next >= 0 && stops && shows && core::item_count() > from && !core::trial) { // the same one as in the row that it comes from
        core::focus(core::item_at(smaller(from + widget_next, core::item_count() - 1)));
        widget_next = -1;
    }

    const bool pressed = core::button(rect, row_id);
    if (core::activated(row_id) && over) // the app may have two with the same key
        clicked = at;
    else if (pressed)
        (core::pressed_by_keyboard() ? asked : let_go_of) = at;
    if (over && input::mouse_clicked(input::right))
        clicked_right = at;
}

void t_table::drag_over(core::t_surface* surface, double top) { // from the row that was clicked to where the mouse is
    if (!input::mouse_down(input::left) || held >= rows.count() || !options->picked.many) {
        held = -1;
        return;
    }
    const t_vec2 mouse = input::mouse_pos();
    if (held_over == held && fabsf(mouse.y - held_at.y) < 4.f * style::scale)
        return;
    const float above = surface->pos.y - mouse.y, below = mouse.y - surface->pos.y - surface->size.y;
    if (above > 0.f || below > 0.f) { // the further out the faster
        surface->scroll_target = clamp(surface->scroll_target + (double)((above > 0.f ? -above : below) * 15.f * animations::delta_time), 0.0, surface->scroll_max);
        ui::animate();
    }
    const double y = clamp(mouse.y, surface->pos.y, surface->pos.y + surface->size.y - 1.f);
    if (const int at = (int)clamp((y - top) / row_height, 0.0, (double)(rows.count() - 1)); std::exchange(held_over, at) != at)
        pick(at, false, true);
}

void t_table::body(const t_rect& rect) {
    const int count = rows.count();
    if (core::t_surface* const before = core::find(body_id); before && !core::trial) {
        if (std::exchange(to_show, false))
            show(position);
        const double most = larger((double)count * row_height - rect.height(), 0.0);
        if (options->follow && before->scroll_target >= before->scroll_max && most > before->scroll_max) { // it's at the end
            before->scroll_target = before->scroll_eased = most;
            ui::animate();
        }
    }
    core::t_surface* const surface = core::begin_surface(body_id, core::t_surface::scroll_area, rect.min, rect.size(), t_vec2(), (double)count * row_height);
    surface->to_side = columns.width() > view;
    const double top = (double)surface->pos.y - surface->scroll;
    const auto row_at = [&](float y) { return clamp((y - top) / row_height, 0.0, (double)count); };
    first_shown = (int)row_at(surface->clip.min.y);
    last_shown = surface->clip.height() > 0.f ? (int)ceil(row_at(surface->clip.max.y)) : first_shown;
    stop = smaller(position >= 0 ? position : first_shown, count - 1);
    if (position < 0 && options->picked.one && *options->picked.one >= 0)
        if (const int at = rows.position_of(*options->picked.one); at >= 0) // the app's
            stop = at;
    if (stop_row >= 0 && stop_row < source->count && (stop < 0 || rows[stop] != stop_row) && core::has_keyboard(id_of(stop_row)))
        left_row = stop_row, left_at = stop_at;
    stop_row = stop >= 0 ? rows[stop] : -1, stop_at = stop;

    const auto build = [&](int at, bool shows) {
        const float y = (float)(top + (double)at * row_height);
        row(at, t_rect(rect.min.x, y, rect.min.x + view, y + row_height), shows);
    };
    // some are there although they don't show: the one with the keyboard, and the one that's held, or it would let go. and a reader
    // gets lost when the one that the keyboard just came from is gone
    int hidden[] = { stop, held < count ? held : -1, accessibility::active && left_at < count && left_at >= 0 && rows[left_at] == left_row ? left_at : -1 };
    std::sort(std::begin(hidden), std::end(hidden));
    const auto build_hidden = [&](int from, int to) {
        for (int i = 0; i < (int)std::size(hidden); i++)
            if (hidden[i] >= from && hidden[i] < to && (i == 0 || hidden[i] != hidden[i - 1]))
                build(hidden[i], false);
    };
    build_hidden(0, first_shown);
    for (int at = first_shown; at < last_shown; at++)
        build(at, true);
    build_hidden(last_shown, INT_MAX);

    if (count == 0)
        nothing(rect);
    else if (clicked < 0 && clicked_right < 0 && (input::mouse_clicked(input::left) || input::mouse_clicked(input::right)) && core::hoverable(surface->rect(), 0) && input::mouse_pos().y >= top + (double)count * row_height) { // under the last one, that's none
        if (options->picked.one)
            result.changed |= std::exchange(*options->picked.one, -1) >= 0;
        if (options->picked.many && options->picked.many->count() > 0) {
            options->picked.many->clear();
            result.changed = true;
        }
    }
    if (typed_in >= 0 && !core::typing()) // up and down stay in the column
        for (const int key : { keys::up, keys::down }) {
            const int next = typed_in + (key == keys::up ? -1 : 1);
            if (next < 0 || next >= count || core::key_taken(key) || !core::focus_key(widget_seen, key, false))
                continue;
            typed_in = next;
            widget_next = widget_at;
            show(next);
        }
    if (held >= 0 && !core::trial)
        drag_over(surface, top);
    core::end_surface();
}

void t_table::show_cut() { // all of a text that there's no room for, where the mouse is on it
    if (cut.text.empty())
        return;
    core::last = { hash("##cut", body_id), cut.rect, cut.surface, false };
    tooltip(cut.text.c_str());
    cut.text.clear();
}

void t_table::nothing(const t_rect& rect) {
    const char* const text = source->count > 0 && !options->find.empty() ? table_words.none : options->empty;
    if (!text)
        return;
    const t_rect place(rect.min.x, rect.min.y, rect.min.x + view, rect.min.y + smaller(rect.height(), row_height * 5.f));
    core::add(place, 0);
    accessibility::item(e_role::text, text);
    const std::string_view fits = render::text::fitting(text, place.width() - side * 2.f);
    draw(place.center() - t_vec2(width_of(fits), line) * 0.5f, style::themes::active.table.faint, fits);
}

void t_table::bar_below(const t_rect& rect) { // like core::scrollbar(), for what's scrolled to the side
    const float all = columns.width(), inset = clamp(whole((rect.height() - 2.f) * 0.5f), 0.f, 3.f);
    if (all <= view)
        return;
    const t_id bar_id = hash("##sideways", id);
    t_rect track = rect;
    track.expand(t_vec2(-inset, -inset));
    const float width = clamp(track.width() * view / all, style::scrollbar::grab_min, track.width()), free = track.width() - width;
    core::add(rect, bar_id, core::item_no_focus);
    bool hovered = false, held_now = false;
    core::button(rect, bar_id, &hovered, &held_now, core::item_no_focus | core::item_moves);
    float left = free * saturate(sideways / (all - view));
    if (core::activated(bar_id)) {
        const float at = input::mouse_pos().x - track.min.x - left;
        grabbed = at >= 0.f && at < width ? at : width * 0.5f; // next to it, it jumps there
    }
    if (held_now && free > 0.f && !core::trial) {
        left = clamp(input::mouse_pos().x - grabbed - track.min.x, 0.f, free);
        sideways_to = left / free * (all - view);
        ui::animate();
    }
    const style::t_look::t_scrollbar& look = style::themes::active.scrollbar;
    core::drawlist()->fill_rect(rect.min, rect.max, look.track);
    core::drawlist()->fill_rect(track.min + t_vec2(left, 0.f), t_vec2(track.min.x + left + width, track.max.y), t_color(animations::set(bar_id, look.grab.get(hovered, held_now).get(), style::themes::active.color_speed)), style::scrollbar::rounding);
}

t_table_result t_table::build(const char* label, const t_table_source& from, const t_table_options& with) {
    const std::optional<t_remembered> before = core::trial ? std::optional(static_cast<const t_remembered&>(*this)) : std::nullopt; // nobody sees this frame, so nothing is remembered of it
    seen = ui::time;
    source = &from, options = &with;
    result = {};
    id = core::id(label), body_id = hash("##rows", id);
    line = core::font_size(), side = whole(style::frame::size_padding.x * 0.8f);
    row_height = row_height_of(from, with);
    view = larger(whole(core::room().x) - style::scrollbar::width, line);
    clicked = clicked_right = let_go_of = asked = typed_in = -1;

    if (columns.follow(from))
        rows.forget();
    if (with.columns && columns_text != *with.columns) { // the first time, or the app changed it
        columns_text = *with.columns;
        columns.read(from, columns_text);
        result.ordered = true;
    }
    else if (with.order) {
        const auto it = std::find_if(columns.all.begin(), columns.all.end(), [&](const t_one& one) { return one.column == with.order->column; });
        columns.sort_by(it != columns.all.end() ? it->name : 0, with.order->down);
    }
    if (scale != style::scale || font_size != line) {
        columns.forget_sizes();
        sideways_to *= scale > 0.f ? style::scale / scale : 1.f;
        sideways = sideways_to;
        scale = style::scale, font_size = line;
    }
    key = nullptr;
    for (int i = from.column_count - 1; i >= 0; i--)
        if (const t_table_column& column = from.column(from.columns, i); column.key && (column.show.kind != t_table_value::nothing || column.by))
            key = column.show.kind != t_table_value::nothing ? &column.show : &column.by;

    rows_before = rows.known();
    if (!core::trial || from.count != rows_before) {
        std::vector<int> also;
        if (key && (from.count != rows_before || with.version != version))
            for (const t_known& it : known)
                also.push_back(it.row);
        rows.follow(from, { .find = with.find, .key = key, .version = with.version, .first = first_shown, .last = last_shown, .also = &also });
    }
    if (!core::trial) {
        follow_rows();
        drop_gone();
    }
    arrange();
    take_keys();
    place_columns();
    const float bar = below();
    const t_vec2 pos = whole(core::cursor());
    const t_rect all(pos, pos + t_vec2(view + style::scrollbar::width, height_of(from, with, row_height, bar)));
    core::layout(all);
    take_wheel(all);
    accessibility::begin(id, e_role::table, label, { .state = options->picked.many ? accessibility::state_many : 0u, .count = rows.count() });
    accessibility::extent(all);
    names(t_rect(pos, pos + t_vec2(view, row_height)));
    body(t_rect(t_vec2(pos.x, pos.y + row_height), t_vec2(all.max.x, all.max.y - bar)));
    bar_below(t_rect(pos.x, all.max.y - bar, pos.x + view, all.max.y));
    accessibility::end();
    show_cut();
    core::push_id((int)id);
    columns_menu(t_rect(pos, pos + t_vec2(view, row_height)));
    core::pop_id();

    if (!core::trial) {
        take_clicks();
        note_rows();
    }
    if (columns.changed && core::active() == 0 && !core::trial) {
        columns.changed = false;
        columns_text = columns.text(from);
        if (with.columns)
            *with.columns = columns_text;
    }
    result.ordered &= with.order != nullptr && !core::trial;
    if (result.ordered) {
        const t_one* const sorted = columns.sorted();
        *with.order = { sorted ? sorted->column : -1, columns.down };
    }
    result.count = rows.count();
    // what comes after it, a menu::context() or a tooltip(), is about the row that the keyboard is on, and for the mouse all of them
    core::t_surface* const surface = core::find(body_id);
    const t_id at = position >= 0 && position < rows.count() ? id_of(rows[position]) : 0;
    t_rect about = surface->rect();
    if (core::has_keyboard(at) && !input::mouse_clicked(input::right)) {
        about.min.y = (float)(surface->pos.y - surface->scroll + (double)position * row_height);
        about.max.y = about.min.y + row_height;
    }
    core::last = { at, about, surface, true };
    if (before)
        static_cast<t_remembered&>(*this) = *before;
    return result;
}

void t_table::rest() { // what it knows about a million rows is a lot of memory
    if (seen < 0.0 || ui::time - seen < 60.0)
        return;
    rows.let_go();
    seen = -1.0;
}

t_table_result celosia::widgets::table(const char* label, const t_table_source& source, const t_table_options& options) {
    if (core::measuring()) {
        const auto known = tables.find(core::id(label));
        core::layout(t_vec2(whole(core::room().x), height_of(source, options, row_height_of(source, options), known != tables.end() ? known->second.below() : 0.f)));
        return {};
    }
    ui::after_frames([] {
        for (auto& [id, one] : tables)
            one.rest();
    });
    return tables[core::id(label)].build(label, source, options);
}

static const celosia::ui::t_kept kept(tables);
