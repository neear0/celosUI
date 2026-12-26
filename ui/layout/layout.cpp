#include "../ui.h"
#include <algorithm>

// cells narrow the surface's layout down to a part of it (core::begin_cell()). how wide or tall one is that fits what's in
// it, and how tall it is to line it up, comes from measuring it first: a run of the same function that only takes up room

using celosia::layout::t_size, celosia::layout::t_cell;

static constexpr int max_cells = 32; // of a row or column, more are for grid()

static void fill_in(const t_cell& cell, int index) { // index: its ids are its own, -1 when it isn't one of several
    if (index >= 0)
        celosia::core::push_id(index);
    cell();
    if (index >= 0)
        celosia::core::pop_id();
}

static t_vec2 measure_in(const t_cell& cell, int index, t_vec2 size, bool fills) { // in a cell that big at the cursor
    using namespace celosia;
    core::begin_measure();
    const t_vec2 pos = core::cursor();
    const core::t_cell_before before = core::begin_cell(t_rect(pos, pos + size), fills);
    fill_in(cell, index);
    const t_vec2 out = core::end_cell(before);
    core::end_measure();
    return larger(out, t_vec2(0.f, 0.f));
}

// the ones that grow share what's left, one that hits its limit leaves the rest to the others
void celosia::layout::share(const t_size* sizes, int count, float room, float* out) {
    const float scale = celosia::style::scale;
    const auto at_scale = [&](float size) { return size == FLT_MAX ? FLT_MAX : rounded(size * scale); };
    const auto settled = [&](int i) { return out[i] >= 0.f; };
    float left = room;
    for (int i = 0; i < count; i++) {
        out[i] = sizes[i].grows > 0.f ? -1.f : larger(out[i], 0.f);
        left -= larger(out[i], 0.f);
    }
    for (bool again = true; again; ) {
        again = false;
        float shares = 0.f, over = 0.f; // over: how much more the limits add up to than what they'd get
        for (int i = 0; i < count; i++)
            shares += settled(i) ? 0.f : sizes[i].grows;
        if (shares <= 0.f)
            break;
        const auto get = [&](int i) { return left * sizes[i].grows / shares; };
        for (int i = 0; i < count; i++)
            if (!settled(i))
                over += clamp(get(i), at_scale(sizes[i].min), larger(at_scale(sizes[i].min), at_scale(sizes[i].max))) - get(i);
        float taken = 0.f;
        for (int i = 0; i < count; i++) { // too much: the ones at their least are settled, too little: the ones at their most
            if (settled(i))
                continue;
            const float least = at_scale(sizes[i].min), most = larger(least, at_scale(sizes[i].max));
            const bool at_least = over > 0.f && get(i) < least, at_most = over < 0.f && get(i) > most;
            if (at_least || at_most) {
                out[i] = larger(at_least ? least : most, 0.f);
                taken += out[i];
                again = true;
            }
        }
        if (again) {
            left -= taken;
            continue;
        }
        float at = 0.f; // on whole pixels, the last one ends where the room does
        for (int i = 0; i < count; i++)
            if (!settled(i)) {
                const float least = at_scale(sizes[i].min), most = larger(least, at_scale(sizes[i].max));
                const float to = at + clamp(get(i), least, most);
                out[i] = larger(rounded(to) - rounded(at), 0.f);
                at = to;
            }
    }
}

static void sizes_of(const t_size* sizes, const t_cell* cells, int count, t_vec2 room, bool across, float* out) {
    const float scale = celosia::style::scale;
    std::fill_n(out, count, 0.f);
    for (int i = 0; i < count; i++) {
        if (sizes[i].fits) {
            const t_vec2 size = measure_in(cells[i], i, room, !across);
            const float fitting = ceilf(across ? size.x : size.y), least = rounded(sizes[i].min * scale);
            out[i] = larger(least, sizes[i].max == FLT_MAX ? fitting : smaller(fitting, rounded(sizes[i].max * scale)));
        }
        else if (sizes[i].grows <= 0.f)
            out[i] = rounded(sizes[i].size * scale);
    }
    share(sizes, count, (across ? room.x : room.y) - rounded(celosia::style::layout::gap) * (count - 1), out);
}

void celosia::layout::row(const t_size* sizes, const t_cell* cells, int count) {
    assert(count <= max_cells);
    count = smaller(count, max_cells);
    if (count <= 0)
        return;
    const t_vec2 pos = core::cursor(), room = core::room();
    const float gap = rounded(style::layout::gap);
    float widths[max_cells], heights[max_cells] = {};
    sizes_of(sizes, cells, count, room, true, widths);
    float tallest = 0.f;
    if (style::layout::align > 0.f)
        for (int i = 0; i < count; i++) {
            heights[i] = measure_in(cells[i], i, t_vec2(widths[i], room.y), !sizes[i].fits).y;
            tallest = larger(tallest, heights[i]);
        }
    float x = pos.x, bottom = pos.y;
    for (int i = 0; i < count; i++) {
        const t_vec2 at(x, pos.y + whole((tallest - heights[i]) * style::layout::align));
        const core::t_cell_before before = core::begin_cell(t_rect(at, t_vec2(x + widths[i], pos.y + room.y)), !sizes[i].fits);
        fill_in(cells[i], i);
        bottom = larger(bottom, at.y + core::end_cell(before).y);
        x += widths[i] + gap;
    }
    core::layout(t_vec2(x - gap - pos.x, bottom - pos.y));
}

void celosia::layout::column(const t_size* sizes, const t_cell* cells, int count, float height) {
    assert(count <= max_cells);
    count = smaller(count, max_cells);
    if (count <= 0)
        return;
    const t_vec2 pos = core::cursor(), room(core::room().x, height > 0.f ? height : core::room().y);
    const float gap = rounded(style::layout::gap);
    float heights[max_cells];
    sizes_of(sizes, cells, count, room, false, heights);
    float y = pos.y;
    for (int i = 0; i < count; i++) {
        const core::t_cell_before before = core::begin_cell(t_rect(t_vec2(pos.x, y), t_vec2(pos.x + room.x, y + heights[i])), true);
        fill_in(cells[i], i);
        core::end_cell(before);
        y += heights[i] + gap;
    }
    core::layout(t_vec2(room.x, y - gap - pos.y));
}

celosia::layout::t_columns celosia::layout::columns(float min_width) {
    const float room = core::room().x, gap = rounded(style::layout::gap), least = larger(rounded(min_width * style::scale), 1.f);
    const int count = larger((int)((room + gap) / (least + gap)), 1);
    return { count, (room - gap * (count - 1)) / count, gap };
}

void celosia::layout::grid(float min_width, int count, void (*fill)(void* data, int index), void* data) {
    if (count <= 0)
        return;
    const t_vec2 pos = core::cursor(), room = core::room();
    const t_columns all = columns(min_width);
    float y = pos.y;
    for (int i = 0; i < count; i += all.count) {
        float bottom = y;
        for (int k = i; k < smaller(i + all.count, count); k++) {
            const core::t_cell_before before = core::begin_cell(t_rect(pos.x + all.left(k - i), y, pos.x + all.right(k - i), pos.y + room.y), true);
            core::push_id(k);
            fill(data, k);
            core::pop_id();
            bottom = larger(bottom, y + core::end_cell(before).y);
        }
        y = bottom + all.gap;
    }
    core::layout(t_vec2(room.x, y - all.gap - pos.y));
}

void celosia::layout::flow(int count, void (*fill)(void* data, int index), void* data) {
    if (count <= 0)
        return;
    static std::vector<t_vec2> sizes; // what's in one can be a flow too, its sizes come after these
    const size_t first = sizes.size();
    const t_vec2 pos = core::cursor(), room = core::room();
    const float gap = rounded(style::layout::gap);
    for (int i = 0; i < count; i++) {
        const auto one = [&] { fill(data, i); };
        const t_vec2 size = measure_in(cell(one), i, room, false);
        sizes.push_back(t_vec2(ceilf(size.x), size.y));
    }
    float widest = 0.f, y = pos.y;
    for (int i = 0, end = 0; i < count; i = end) {
        float width = -gap, height = 0.f;
        for (; end < count && (end == i || width + gap + sizes[first + end].x <= room.x); end++) {
            width += gap + sizes[first + end].x;
            height = larger(height, sizes[first + end].y);
        }
        float x = pos.x;
        for (int k = i; k < end; k++) {
            const t_vec2 size = sizes[first + k], at(x, y + whole((height - size.y) * style::layout::align));
            const core::t_cell_before before = core::begin_cell(t_rect(at, t_vec2(at.x + size.x, pos.y + room.y)), false);
            core::push_id(k);
            fill(data, k);
            core::pop_id();
            core::end_cell(before);
            x += size.x + gap;
        }
        widest = larger(widest, width);
        y += height + gap;
    }
    sizes.resize(first);
    core::layout(t_vec2(widest, y - gap - pos.y));
}

t_vec2 celosia::layout::measure_cell(const t_cell& fill, float width) {
    return measure_in(fill, -1, t_vec2(width > 0.f ? width : core::room().x, core::room().y), core::fill_width(-1.f) >= 0.f);
}
