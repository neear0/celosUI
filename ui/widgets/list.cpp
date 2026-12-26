#include "../ui.h"
#include "list.h"
#include <algorithm>

// list(): only the rows that show are built, what the others take up is remembered from when they last showed, or
// estimated from the ones that have. so 100,000 rows cost what the 20 on screen do. what a row above the ones on screen
// takes up can turn out different once it's built, then the surface scrolls by the difference and what's on screen stays put.
// with a width there are several next to each other in each row

using celosia::lists::t_heights;
using celosia::lists::t_built;
using celosia::lists::t_list;

t_heights::t_node t_heights::up_to(int row) const {
    t_node total;
    for (int i = row; i > 0; i -= i & -i) {
        total.sum += tree[i - 1].sum;
        total.known += tree[i - 1].known;
    }
    return total;
}

double t_heights::top(int row) const {
    const t_node before = up_to(row);
    return before.sum + (double)(row - before.known) * estimate;
}

void t_heights::resize(int count) {
    const int before = this->count();
    rows.resize(count, -1.f);
    tree.resize(count);
    for (int i = before + 1; i <= count; i++) {
        const t_node all = up_to(i - 1), rest = up_to(i - (i & -i));
        tree[i - 1] = { all.sum - rest.sum, all.known - rest.known };
    }
}

void t_heights::enlarge(float factor) {
    estimate *= factor;
    for (float& row : rows)
        row *= factor;
    for (t_node& node : tree)
        node.sum *= factor;
}

void t_heights::forget() {
    std::fill(rows.begin(), rows.end(), -1.f);
    std::fill(tree.begin(), tree.end(), t_node());
}

void t_heights::set(int row, float height) {
    if (rows[row] == height)
        return;
    const float change = height - larger(rows[row], 0.f);
    const int known = rows[row] < 0.f ? 1 : 0;
    rows[row] = height;
    for (int i = row + 1; i <= count(); i += i & -i) {
        tree[i - 1].sum += change;
        tree[i - 1].known += known;
    }
}

int t_heights::at(double y) const {
    int row = 0;
    int step = 1;
    while (step <= count() / 2)
        step *= 2;
    for (; step > 0; step /= 2) {
        if (row + step > count())
            continue;
        const t_node& node = tree[row + step - 1];
        const double height = node.sum + (double)(step - node.known) * estimate;
        if (height <= y) { // the row is after these
            y -= height;
            row += step;
        }
    }
    return row;
}

void t_list::count(int rows) {
    const size_t before = numbers.size();
    if (before == 0)
        return;
    numbers.resize(rows);
    for (size_t i = before; i < numbers.size(); i++)
        numbers[i] = next_number++;
}

static std::unordered_map<t_id, t_list> all_lists;

bool celosia::lists::build(const char* label, int all, void (*fill)(void* data, int index), void* data, const widgets::t_list_options& options, t_order* order) {
    const bool cells = options.min_width > 0.f; // there are several in each row
    const layout::t_columns columns = cells ? layout::columns(options.min_width) : layout::t_columns{ 1, 0.f, style::general::spacing.y };
    all = larger(all, 0);
    if (core::measuring()) { // as far as it's known
        const int count = (all + columns.count - 1) / columns.count;
        const auto known = all_lists.find(core::id(label));
        const float row_height = rounded(core::font_size() + style::frame::size_padding.y + columns.gap);
        const float height = known != all_lists.end() && known->second.heights.count() == count ? (float)known->second.heights.top(count) : row_height * count;
        core::layout(t_vec2(core::available().x, larger(height - columns.gap, 0.f)));
        return false;
    }
    const t_id list_id = core::id(label);
    t_list& l = all_lists[list_id];
    if (order)
        all = order->begin(l, list_id);
    l.count(all);
    const int count = (all + columns.count - 1) / columns.count;
    t_heights& heights = l.heights;
    core::t_surface* s = core::surface();
    if (heights.estimate == 0.f)
        heights.estimate = rounded(core::font_size() + style::frame::size_padding.y + columns.gap);
    const int rows_before = heights.count();
    if (l.columns == columns.count)
        heights.resize(count);
    if (l.scale > 0.f && l.scale != style::scale) { // the surface is scrolled as much further
        const float larger = style::scale / l.scale;
        heights.enlarge(larger);
        l.total *= larger, l.end *= larger;
    }

    // where it begins. millions of pixels up the cursor is only close to that, then it's where it was last
    const double content_top = core::content_top(s), above = whole(s->cursor.y) - content_top;
    if (s->scroll < 4000000.0 || fabs(above - l.above) > 16.0)
        l.above = above;
    const double start = content_top + l.above;
    const float left = s->cursor.x - s->pos.x;
    const bool at_end = s->scroll_target >= s->scroll_max - 0.01 || s->scroll_target == l.end; // or nobody scrolled since it was sent there. fingers that go up slowly take it less than a pixel away
    int first = heights.at(larger(s->clip.min.y - start, 0.0)); // the first row that shows, it stays where it is
    const float content_max = s->cursor_max.y;
    const double first_y = start + heights.top(first);
    int goal = heights.at(larger(s->clip.min.y - start + s->scroll_target - s->scroll, 0.0)); // and where it's scrolling to
    const double goal_top = heights.top(goal);
    if (l.width != s->work.width() || l.scale != style::scale || l.font_size != core::font_size()) { // text wraps elsewhere, or everything has another size
        heights.forget();
        l.width = s->work.width();
        l.scale = style::scale;
        l.font_size = core::font_size();
        l.averaged = 0;
    }
    if (l.columns != columns.count) { // what's the first one in those rows is in other ones now
        heights.forget();
        heights.resize(count);
        first = smaller(first * l.columns / columns.count, count);
        goal = smaller(goal * l.columns / columns.count, count);
        l.columns = columns.count;
        l.averaged = 0;
    }

    core::push_id(label);
    accessibility::begin(list_id, accessibility::e_role::list, label, { .count = all });
    int keyboard = -1; // the row it's in. it may have come there after that was built, the ones next to it have to be there when the next key comes
    for (const t_built& one : l.built)
        if (core::keyboard_from() >= one.from && core::keyboard_from() < one.to)
            keyboard = one.index / columns.count;
    l.built.clear();
    const auto add = [&](int i) {
        const int items = core::item_count();
        core::t_last row{ .rect = t_rect(core::cursor(), core::cursor() + t_vec2(core::room().x, 0.f)), .surface = s, .vertices = s->drawlist.vertices.size(), .indices = s->drawlist.indices.size(), .areas = (int)s->children.size() };
        core::push_id(l.number(i));
        accessibility::begin(core::id("##row"), accessibility::e_role::row, nullptr, { .position = i + 1, .count = all });
        fill(data, i);
        accessibility::end();
        if (order) {
            row.id = core::id("##row");
            row.rect.max.y = larger(row.rect.min.y, cells ? s->cursor_max.y : s->cursor.y - style::general::spacing.y);
            order->add(i, row, items, columns);
        }
        core::pop_id();
        l.built.push_back({ i, items, core::item_count() });
    };
    const auto build = [&](int row, double y, bool shows) { // returns where the next one goes
        core::set_cursor(left, y - s->pos.y + s->scroll);
        if (cells) {
            const t_vec2 pos = core::cursor(), room = core::room();
            float height = 0.f;
            for (int column = 0; column < columns.count && row * columns.count + column < all; column++) {
                const core::t_cell_before before = core::begin_cell(t_rect(pos.x + columns.left(column), pos.y, pos.x + columns.right(column), pos.y + room.y), true);
                add(row * columns.count + column);
                height = larger(height, core::end_cell(before).y);
            }
            core::layout(t_vec2(room.x, height));
        }
        else
            add(row);
        const float height = larger((float)(s->cursor.y - y) + columns.gap - style::general::spacing.y, 0.f);
        if (shows || heights.rows[row] < 0.f) // one that's far away isn't measured as well
            heights.set(row, height);
        return y + height;
    };
    float y = 0.f; // where page down or the like sends the keyboard
    const int sent_to = core::keyboard_goes(s->id, &y) ? heights.at(larger(y - start, 0.0)) : -1;
    // a few rows that don't show are built without being drawn, for the keyboard to go to: the ones next to those that show
    // and next to the one it's in, where it's sent, and both ends of the list
    const auto build_hidden = [&](int from, int to, int next) {
        const int at = keyboard < 0 ? next : keyboard;
        int hidden[] = { 0, next, at - 1, at, at + 1, sent_to < 0 ? next : sent_to, count - 1 };
        std::sort(std::begin(hidden), std::end(hidden)); // tab goes through items in the order they're built
        const t_rect clip = s->clip;
        s->clip = t_rect();
        s->drawlist.push_clip(t_vec2(0.f, 0.f), t_vec2(0.f, 0.f));
        for (int k = 0; k < (int)std::size(hidden); k++)
            if (hidden[k] >= from && hidden[k] < to && (k == 0 || hidden[k] != hidden[k - 1]))
                build(hidden[k], first_y + heights.top(hidden[k]) - heights.top(first), false);
        s->drawlist.pop_clip();
        s->clip = clip;
    };

    build_hidden(0, first, first - 1);
    int end = first;
    for (double y = first_y; end < count && y < s->clip.max.y; end++)
        y = build(end, y, true);
    build_hidden(end, count, end);
    accessibility::end();
    core::pop_id();

    const t_heights::t_node known = heights.up_to(count);
    if (known.known >= larger(l.averaged * 2, 1)) { // now and then, every time would keep moving the scrollbar
        heights.estimate = larger(rounded((float)(known.sum / known.known)), 1.f);
        l.averaged = known.known;
    }

    // what comes after the list goes where the rows on screen say it does, the surface's content gets as long as it is now
    const double total = heights.top(count), moved = start + heights.top(first) - first_y;
    core::set_cursor(left, start + total - moved - s->pos.y + s->scroll);
    s->cursor_max.y = larger(content_max, (float)(start + total - (count > 0 ? columns.gap : 0.f)));
    s->scroll += moved; // from the next frame on, this one's items have their place already
    s->scroll_eased += moved;
    s->scroll_target += heights.top(goal) - goal_top;
    const t_vec2 under = s->cursor;
    const bool changed = order && order->end(t_rect(under, t_vec2(under.x + core::room().x, larger(under.y, s->in_cell ? s->cell.max.y : s->clip.max.y))));

    // at the end it stays there while the rows' heights turn out, and when some are added if it's to follow
    if (at_end && !s->sent && (options.follow || (rows_before == count && s->scroll_max > 0.0))) {
        s->scroll_target = larger(0.0, s->content_height + total - l.total + s->padding.y * 2.f - s->inner.height()); // content is last frame's
        if (s->scroll_target - s->scroll_eased > s->inner.height()) // far away, it doesn't scroll through all of it
            s->scroll_eased = s->scroll_target;
        l.end = s->scroll_target;
    }
    else
        l.end = -1.0;
    l.total = total;
    return changed;
}

void celosia::widgets::list(const char* label, int count, void (*row)(void* data, int index), void* data, const t_list_options& options) {
    lists::build(label, count, row, data, options, nullptr);
}

static const celosia::ui::t_kept kept(all_lists);
