#include "../ui.h"
#include "list.h"
#include <algorithm>

// list() given the rows themselves. each one can be dragged, and takes others over and under it: what's on its way is one of its rows, one
// of another list's or anything else of that type. alt and the arrows move the one the keyboard is in

using namespace celosia;

namespace {
    struct t_dragged { // the row that's on its way
        t_id from = 0; // widgets::drag::from(), of anything else that's another one
        t_id list = 0;
        int number = 0, count = 0; // how many rows there were
        bool shares = false;
        std::shared_ptr<const void> what;
    };
    struct t_shown { t_id list = 0; int number = 0; }; // it was moved by a key, the next frame scrolls there
}
static t_dragged dragged;
static std::vector<t_dragged> leave; // another list has them now
static t_shown to_show;

void lists::t_heights::moved() {
    tree.assign(rows.size(), {});
    for (int i = 1; i <= count(); i++) {
        t_node& node = tree[i - 1];
        node.sum += larger(rows[i - 1], 0.f);
        node.known += rows[i - 1] >= 0.f;
        if (const int above = i + (i & -i); above <= count()) {
            tree[above - 1].sum += node.sum;
            tree[above - 1].known += node.known;
        }
    }
}

namespace {
    struct t_ordered final : lists::t_order {
        const widgets::t_rows& rows;
        const widgets::t_list_options& options;
        lists::t_list* list = nullptr;
        t_id id = 0;
        int count = 0;
        bool changed = false;
        int to = -1;                    // what was let go goes before this one
        int moves = -1, moves_to = -1;  // by a key

        t_ordered(const widgets::t_rows& rows, const widgets::t_list_options& options) : rows(rows), options(options) {}

        int where(const t_dragged& row) const { // it is by now, -1 when that can't be said
            const int at = list->where(row.number);
            if (!rows.same) // the app put some in or took some out, it could be any
                return at < count && row.count == count ? at : -1;
            if (at >= 0 && at < count && rows.same(rows.data, at, row.what.get()))
                return at;
            for (int i = 0; i < count; i++)
                if (rows.same(rows.data, i, row.what.get()))
                    return i;
            return -1;
        }

        void keep_numbers() {
            if (!list->numbers.empty() || count == 0)
                return;
            list->numbers.resize(count);
            std::iota(list->numbers.begin(), list->numbers.end(), 0);
            list->next_number = count;
        }
        template<class T> static void rotate(std::vector<T>& all, int from, int to) {
            const auto one = all.begin() + from;
            if (from < to)
                std::rotate(one, one + 1, all.begin() + to + 1);
            else
                std::rotate(all.begin() + to, one, one + 1);
        }
        bool in_one_column() const { return list->heights.count() == count; }

        void move(int from, int to) {
            rows.move(rows.data, from, to);
            keep_numbers();
            rotate(list->numbers, from, to);
            if (in_one_column()) {
                rotate(list->heights.rows, from, to);
                list->heights.moved();
            }
            changed = true;
        }
        void take_out(int at) {
            rows.erase(rows.data, at);
            keep_numbers();
            list->numbers.erase(list->numbers.begin() + at);
            if (in_one_column()) {
                list->heights.rows.erase(list->heights.rows.begin() + at);
                list->heights.moved();
            }
            count--;
            changed = true;
        }
        void put_in(int at, const void* what) {
            rows.insert(rows.data, at, what);
            keep_numbers();
            list->numbers.insert(list->numbers.begin() + at, list->next_number++);
            if (in_one_column()) {
                list->heights.rows.insert(list->heights.rows.begin() + at, -1.f);
                list->heights.moved();
            }
            count++;
            changed = true;
        }

        int begin(lists::t_list& of, t_id list_id) override {
            list = &of;
            id = list_id;
            count = rows.size(rows.data);
            for (size_t i = leave.size(); i-- > 0 && !core::trial;)
                if (leave[i].list == id) {
                    const t_dragged row = leave[i];
                    leave.erase(leave.begin() + i);
                    if (const int at = where(row); at >= 0)
                        take_out(at);
                }
            return count;
        }

        void add(int index, const core::t_last& row, int items, const layout::t_columns& columns) override {
            const int flags = core::item_count() == items ? core::item_none : core::item_no_focus; // the keyboard goes to what's in it, if there's anything
            core::add(row.rect, row.id, flags);
            core::button(row.rect, row.id, nullptr, nullptr, flags); // after what's in it, so a click on that is that's
            const core::t_last whole_row = { .id = row.id, .rect = row.rect, .surface = row.surface, .takes_focus = core::last.takes_focus, .vertices = row.vertices, .indices = row.indices, .areas = row.areas };
            core::last = whole_row;
            if (widgets::drag::starts(rows.kind, 0)) {
                dragged = { widgets::drag::from(), id, list->number(index), count, options.shares, rows.copy(rows.data, index) };
                widgets::drag::begin(dragged.what, nullptr);
            }
            widgets::drag::on_its_way(true);
            if (core::trial)
                return;
            if (to_show.list == id && to_show.number == list->number(index)) {
                core::show(row.surface->id, row.rect);
                to_show = {};
            }
            if (takes())
                if (const widgets::t_landed landed = widgets::lands(rows.kind, columns.count > 1 ? widgets::takes_beside : widgets::takes_between, nullptr); landed.here)
                    to = index + landed.after;
            if (!core::keyboard_in(items))
                return;
            const int by = input::shortcut("Alt+Up", true) ? -columns.count : input::shortcut("Alt+Down", true) ? columns.count
                : columns.count > 1 && input::shortcut("Alt+Left", true) ? (core::mirrored() ? 1 : -1) : columns.count > 1 && input::shortcut("Alt+Right", true) ? (core::mirrored() ? -1 : 1) : 0;
            if (by != 0 && index + by >= 0 && index + by < count) {
                moves = index;
                moves_to = index + by;
            }
        }

        bool takes() const { // what's on its way
            const bool a_row = dragged.from != 0 && dragged.from == widgets::drag::from();
            return a_row && dragged.list == id ? true : options.shares && (!a_row || dragged.shares);
        }

        bool end(const t_rect& under) override {
            if (core::trial)
                return false;
            if (takes() && under.height() > 0.f) { // twice as tall as what shows, so that the mouse is always closer to the last row
                core::last = { .id = hash("##under", id), .rect = t_rect(under.min, under.max + t_vec2(0.f, under.height())), .surface = core::surface() };
                if (widgets::lands(rows.kind, widgets::takes_between, nullptr).here)
                    to = count;
            }
            if (rows.size(rows.data) != count) // a row took itself out while it was built
                return changed;
            if (moves >= 0) {
                move(moves, moves_to);
                to_show = { id, list->number(moves_to) };
                char place[64];
                snprintf(place, sizeof(place), accessibility::words.place, moves_to + 1, count);
                accessibility::announce(place);
                ui::animate();
            }
            if (to < 0)
                return changed;
            if (dragged.from == widgets::drag::from() && dragged.list == id) {
                const int from = where(dragged);
                if (from >= 0 && to != from && to != from + 1)
                    move(from, to > from ? to - 1 : to);
            }
            else if (const void* const what = widgets::drag::what(rows.kind)) {
                put_in(to, what);
                if (dragged.from == widgets::drag::from())
                    leave.push_back(dragged);
            }
            return changed;
        }
    };
}

bool celosia::widgets::list(const char* label, const t_rows& rows, const t_list_options& options) {
    t_ordered order(rows, options);
    return lists::build(label, rows.size(rows.data), rows.fill, rows.data, options, &order);
}

static const ui::t_kept kept(dragged, leave, to_show);
