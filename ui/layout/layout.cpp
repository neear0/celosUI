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

static ImVec2 measure_in(const t_cell& cell, int index, ImVec2 size, bool fills) { // in a cell that big at the cursor
    using namespace celosia;
    core::begin_measure();
    const ImVec2 pos = core::cursor();
    const core::t_cell_before before = core::begin_cell(ImRect(pos, pos + size), fills);
    fill_in(cell, index);
    const ImVec2 out = core::end_cell(before);
    core::end_measure();
    return ImMax(out, ImVec2(0.f, 0.f));
}

// what each gets of room. the ones that grow share what's left, one that hits its limit leaves the rest to the others
static void share(const t_size* sizes, int count, float room, float* out) {
    const float scale = celosia::style::scale;
    const auto at_scale = [&](float size) { return size == FLT_MAX ? FLT_MAX : IM_ROUND(size * scale); };
    float left = room;
    bool settled[max_cells] = {};
    for (int i = 0; i < count; i++)
        if (sizes[i].grows <= 0.f) {
            left -= out[i];
            settled[i] = true;
        }
    for (bool again = true; again; ) {
        again = false;
        float shares = 0.f, over = 0.f; // over: how much more the limits add up to than what they'd get
        for (int i = 0; i < count; i++)
            shares += settled[i] ? 0.f : sizes[i].grows;
        if (shares <= 0.f)
            break;
        const auto get = [&](int i) { return left * sizes[i].grows / shares; };
        for (int i = 0; i < count; i++)
            if (!settled[i])
                over += ImClamp(get(i), at_scale(sizes[i].min), ImMax(at_scale(sizes[i].min), at_scale(sizes[i].max))) - get(i);
        float taken = 0.f;
        for (int i = 0; i < count; i++) { // too much: the ones at their least are settled, too little: the ones at their most
            if (settled[i])
                continue;
            const float least = at_scale(sizes[i].min), most = ImMax(least, at_scale(sizes[i].max));
            const bool at_least = over > 0.f && get(i) < least, at_most = over < 0.f && get(i) > most;
            if (at_least || at_most) {
                out[i] = at_least ? least : most;
                taken += out[i];
                settled[i] = again = true;
            }
        }
        if (again) {
            left -= taken;
            continue;
        }
        float at = 0.f; // on whole pixels, the last one ends where the room does
        for (int i = 0; i < count; i++)
            if (!settled[i]) {
                const float least = at_scale(sizes[i].min), most = ImMax(least, at_scale(sizes[i].max));
                const float to = at + ImClamp(get(i), least, most);
                out[i] = ImMax(IM_ROUND(to) - IM_ROUND(at), 0.f);
                at = to;
            }
    }
}

static void sizes_of(const t_size* sizes, const t_cell* cells, int count, ImVec2 room, bool across, float* out) {
    const float scale = celosia::style::scale;
    std::fill_n(out, count, 0.f);
    for (int i = 0; i < count; i++) {
        if (sizes[i].fits) {
            const ImVec2 size = measure_in(cells[i], i, room, !across);
            const float fitting = ceilf(across ? size.x : size.y), least = IM_ROUND(sizes[i].min * scale);
            out[i] = ImMax(least, sizes[i].max == FLT_MAX ? fitting : ImMin(fitting, IM_ROUND(sizes[i].max * scale)));
        }
        else if (sizes[i].grows <= 0.f)
            out[i] = IM_ROUND(sizes[i].size * scale);
    }
    share(sizes, count, (across ? room.x : room.y) - IM_ROUND(celosia::style::layout::gap) * (count - 1), out);
}

void celosia::layout::row(const t_size* sizes, const t_cell* cells, int count) {
    IM_ASSERT(count <= max_cells);
    count = ImMin(count, max_cells);
    if (count <= 0)
        return;
    const ImVec2 pos = core::cursor(), room = core::room();
    const float gap = IM_ROUND(style::layout::gap);
    float widths[max_cells], heights[max_cells] = {};
    sizes_of(sizes, cells, count, room, true, widths);
    float tallest = 0.f;
    if (style::layout::align > 0.f)
        for (int i = 0; i < count; i++) {
            heights[i] = measure_in(cells[i], i, ImVec2(widths[i], room.y), !sizes[i].fits).y;
            tallest = ImMax(tallest, heights[i]);
        }
    float x = pos.x, bottom = pos.y;
    for (int i = 0; i < count; i++) {
        const ImVec2 at(x, pos.y + IM_TRUNC((tallest - heights[i]) * style::layout::align));
        const core::t_cell_before before = core::begin_cell(ImRect(at, ImVec2(x + widths[i], pos.y + room.y)), !sizes[i].fits);
        fill_in(cells[i], i);
        bottom = ImMax(bottom, at.y + core::end_cell(before).y);
        x += widths[i] + gap;
    }
    core::layout(ImVec2(x - gap - pos.x, bottom - pos.y));
}

void celosia::layout::column(const t_size* sizes, const t_cell* cells, int count, float height) {
    IM_ASSERT(count <= max_cells);
    count = ImMin(count, max_cells);
    if (count <= 0)
        return;
    const ImVec2 pos = core::cursor(), room(core::room().x, height > 0.f ? height : core::room().y);
    const float gap = IM_ROUND(style::layout::gap);
    float heights[max_cells];
    sizes_of(sizes, cells, count, room, false, heights);
    float y = pos.y;
    for (int i = 0; i < count; i++) {
        const core::t_cell_before before = core::begin_cell(ImRect(ImVec2(pos.x, y), ImVec2(pos.x + room.x, y + heights[i])), true);
        fill_in(cells[i], i);
        core::end_cell(before);
        y += heights[i] + gap;
    }
    core::layout(ImVec2(room.x, y - gap - pos.y));
}

void celosia::layout::grid(float min_width, int count, void (*fill)(void* data, int index), void* data) {
    if (count <= 0)
        return;
    const ImVec2 pos = core::cursor(), room = core::room();
    const float gap = IM_ROUND(style::layout::gap), least = ImMax(IM_ROUND(min_width * style::scale), 1.f);
    const int columns = ImMax((int)((room.x + gap) / (least + gap)), 1);
    const float width = (room.x - gap * (columns - 1)) / columns;
    float y = pos.y;
    for (int i = 0; i < count; i += columns) {
        float bottom = y;
        for (int k = i; k < ImMin(i + columns, count); k++) {
            const float left = pos.x + IM_ROUND((width + gap) * (k - i)), right = pos.x + IM_ROUND((width + gap) * (k - i) + width);
            const core::t_cell_before before = core::begin_cell(ImRect(left, y, right, pos.y + room.y), true);
            core::push_id(k);
            fill(data, k);
            core::pop_id();
            bottom = ImMax(bottom, y + core::end_cell(before).y);
        }
        y = bottom + gap;
    }
    core::layout(ImVec2(room.x, y - gap - pos.y));
}

ImVec2 celosia::layout::measure_cell(const t_cell& fill, float width) {
    return measure_in(fill, -1, ImVec2(width > 0.f ? width : core::room().x, core::room().y), core::fill_width(-1.f) >= 0.f);
}
