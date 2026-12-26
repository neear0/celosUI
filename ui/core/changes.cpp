#include "../ui.h"
#include <algorithm>
#include <bit>

// finds out which parts of the window look different than in the frame before. the shapes in the draw lists are put next to the
// ones from last time, in the order they're drawn: where both have the same there's nothing to do, and one that only the last
// frame or only this one has changed the place it's at. glass shows what's under it, so it changes along with that.
// it only decides what's drawn, never how it looks. a frame that's drawn in parts is the same as one that's drawn as a whole

using celosia::core::changes::t_region;
namespace effects = celosia::effects;

// a rectangle costs something beside its pixels, whatever shows in it is drawn once more
static float cost(float width, float height) { return (width + 32.f) * (height + 32.f); }
static float cost(const t_rect& rect) { return cost(rect.width(), rect.height()); }
static t_rect both(t_rect a, const t_rect& b) { a.add(b); return a; }

static t_buffer<t_rect> parts; // the ones add() and contains() work with

static void leave_out(const t_rect& hole) { // of the parts
    for (int i = parts.size() - 1; i >= 0; i--) {
        const t_rect part = parts[i];
        if (!part.overlaps(hole))
            continue;
        parts[i] = parts.back();
        parts.pop_back();
        const float top = larger(part.min.y, hole.min.y), bottom = smaller(part.max.y, hole.max.y);
        if (part.min.y < top)
            parts.push_back(t_rect(part.min.x, part.min.y, part.max.x, top));
        if (bottom < part.max.y)
            parts.push_back(t_rect(part.min.x, bottom, part.max.x, part.max.y));
        if (part.min.x < hole.min.x)
            parts.push_back(t_rect(part.min.x, top, hole.min.x, bottom));
        if (hole.max.x < part.max.x)
            parts.push_back(t_rect(hole.max.x, top, part.max.x, bottom));
    }
}

// one of the first and second, and of all it would overlap when they can't. how much less that costs
static float join(int first, int second, bool overlap, t_rect* joined) {
    float sum = cost(parts[first]) + cost(parts[second]);
    *joined = both(parts[first], parts[second]);
    static std::vector<char> taken;
    taken.assign(parts.size(), 0);
    taken[first] = taken[second] = 1;
    for (int i = 0; i < parts.size() && !overlap; i++)
        if (!taken[i] && joined->overlaps(parts[i])) {
            sum += cost(parts[i]);
            joined->add(parts[i]);
            taken[i] = 1;
            i = -1; // it's larger now
        }
    return sum - cost(*joined);
}

void t_region::add(t_rect rect, bool overlap) {
    static constexpr float far_away = 1e6f; // no window goes there, and what a larger one costs can't be told apart
    whole |= std::isnan(rect.min.x + rect.min.y + rect.max.x + rect.max.y); // there's no telling where that is
    rect.clip_inside(t_rect(-far_away, -far_away, far_away, far_away));
    if (whole || rect.min.x >= rect.max.x || rect.min.y >= rect.max.y)
        return;
    parts.clear();
    parts.push_back(rect);
    for (int i = 0; i < count; i++) {
        if (rects[i].contains(rect))
            return;
        if (!overlap)
            leave_out(rects[i]);
    }
    if (parts.empty())
        return;
    for (int i = 0; i < count; i++)
        parts.push_back(rects[i]);

    while (parts.size() > 1) { // the two that are the best as one, as long as that costs less or there are too many
        t_rect best;
        float most_saved = -FLT_MAX;
        for (int a = 0; a < parts.size(); a++)
            for (int b = a + 1; b < parts.size(); b++) {
                t_rect joined;
                if (const float saved = join(a, b, overlap, &joined); saved > most_saved) {
                    most_saved = saved;
                    best = joined;
                }
            }
        if (most_saved < 0.f && parts.size() <= most)
            break;
        for (int i = parts.size() - 1; i >= 0; i--)
            if (best.contains(parts[i])) {
                parts[i] = parts.back();
                parts.pop_back();
            }
        parts.push_back(best);
    }
    count = parts.size();
    std::copy(parts.begin(), parts.end(), rects);
}

void t_region::add(const t_region& other, bool overlap) {
    if (count == 0) {
        whole |= other.whole;
        std::copy_n(other.rects, count = other.count, rects);
        return;
    }
    whole |= other.whole;
    for (int i = 0; i < other.count; i++)
        add(other.rects[i], overlap);
}

void t_region::clip(const t_rect& to) {
    for (int i = count - 1; i >= 0; i--) {
        rects[i].clip(to);
        if (rects[i].min.x >= rects[i].max.x || rects[i].min.y >= rects[i].max.y)
            rects[i] = rects[--count];
    }
}

bool t_region::overlaps(const t_rect& rect) const {
    for (int i = 0; i < count; i++)
        if (rects[i].overlaps(rect))
            return true;
    return whole;
}

bool t_region::contains(const t_rect& rect) const {
    parts.clear();
    parts.push_back(rect);
    for (int i = 0; i < count && !parts.empty(); i++)
        leave_out(rects[i]);
    return whole || parts.empty();
}

t_rect t_region::bounds() const {
    t_rect out = count > 0 ? rects[0] : t_rect();
    for (int i = 1; i < count; i++)
        out.add(rects[i]);
    return out;
}

float t_region::pixels() const {
    float sum = 0.f;
    for (int i = 0; i < count; i++)
        sum += rects[i].area();
    return sum;
}

namespace {
    struct t_list { // one of the draw lists
        const t_drawlist* from = nullptr; // where it was
        std::vector<t_vertex> vertices;
        std::vector<t_index> indices;
        std::vector<t_draw> commands;
        bool renamed = false;
    };
    struct t_frame {
        t_vec2 size, scale;
        std::vector<t_list> lists; // the first count of them, the others keep their memory
        int count = 0;
        std::vector<std::pair<celosia::t_texture, uint64_t>> textures; // with their versions
        std::vector<effects::t_command> effects;
        std::vector<float> constants;
        std::vector<effects::t_batched> batch;
        std::vector<effects::t_quad> quads;
        std::vector<effects::t_moving> moving;
        bool own_drawing = false; // an app's own callback draws something, there's no telling where
    };
}
static t_frame before;
static bool known = false;    // before is what the last frame looked like, and it was drawn
static bool compared = false; // this frame was

// for the frame being looked at
static std::vector<std::pair<celosia::t_texture, uint64_t>> textures;
static std::vector<celosia::t_texture> repainted; // the ones that have another version now
static std::vector<t_region> lost_before;
static int last_glass = -1;      // the effect that same_behind() looked at last
static t_region found;
static float enough = 0.f;       // pixels, see nearly_all
static bool own_drawing = false; // see t_frame
static int wide = 0;             // how often it may still look far ahead, see find_same()

// putting a part together with the ones before takes longer than finding it, and in a frame where something scrolls there are
// hundreds. after the first few they only leave a mark in a grid over the window, and what's marked becomes a few rectangles
namespace {
    struct t_marks {
        static constexpr int side = 64;  // it has as many columns as rows
        uint64_t lines[2][side];         // the columns and the rows, with a bit for each cell
        float from[2][side], to[2][side]; // where what's marked begins and ends in each
        float cell[2];
        int count = 0, all = 0; // cells

        struct t_span { int first = 0, last = side - 1; }; // columns or rows
        static uint64_t bits(t_span s) { return (~0ull << s.first) & (~0ull >> (side - 1 - s.last)); }
        static t_span span(uint64_t bits) { return { std::countr_zero(bits), side - 1 - std::countl_zero(bits) }; }

        struct t_part { // of the grid, and where it's best cut in two
            t_span spans[2];
            float saves = 0.f;     // of what drawing it costs
            int axis = 0, cut = 0; // the first line after it
        };

        void clear(const t_vec2& size) {
            all = 1;
            count = 0;
            for (int axis = 0; axis < 2; axis++) {
                cell[axis] = larger(ceilf(size[axis] / side), 1.f);
                all *= (int)ceilf(size[axis] / cell[axis]);
                for (int i = 0; i < side; i++) {
                    lines[axis][i] = 0;
                    from[axis][i] = FLT_MAX;
                    to[axis][i] = 0.f;
                }
            }
        }

        void add(const t_rect& area) { // that's in the window
            t_span spans[2];
            for (int axis = 0; axis < 2; axis++)
                spans[axis] = { (int)(area.min[axis] / cell[axis]), (int)((ceilf(area.max[axis]) - 1.f) / cell[axis]) };
            for (int axis = 0; axis < 2; axis++) {
                const uint64_t across = bits(spans[1 - axis]);
                for (int i = spans[axis].first; i <= spans[axis].last; i++) {
                    count += axis ? std::popcount(across & ~lines[axis][i]) : 0;
                    lines[axis][i] |= across;
                    from[axis][i] = smaller(from[axis][i], larger(area.min[axis], (float)i * cell[axis]));
                    to[axis][i] = larger(to[axis][i], smaller(area.max[axis], (float)(i + 1) * cell[axis]));
                }
            }
        }

        float length(int axis, t_span s) const { return to[axis][s.last] - from[axis][s.first]; }
        t_rect rect(const t_part& part) const {
            const t_span x = part.spans[0], y = part.spans[1];
            return t_rect(from[0][x.first], from[1][y.first], to[0][x.last], to[1][y.last]);
        }

        t_part part(t_span x, t_span y) const { // what's marked in there
            t_part out;
            uint64_t used[2] = {};
            for (int i = y.first; i <= y.last; i++)
                used[0] |= lines[1][i] & bits(x);
            for (int i = x.first; i <= x.last; i++)
                used[1] |= lines[0][i] & bits(y);
            out.spans[0] = span(used[0]);
            out.spans[1] = span(used[1]);

            const float whole = cost(rect(out));
            for (int axis = 0; axis < 2; axis++) {
                const t_span along = out.spans[axis];
                const uint64_t across = used[1 - axis];
                const auto cost_of = [&](t_span s, uint64_t cells) { return cost(length(axis, s), length(1 - axis, span(cells))); };
                float before[side];
                uint64_t seen = 0;
                for (int i = along.first, end = i; i < along.last; i++) {
                    const uint64_t here = lines[axis][i] & across;
                    end = here ? i : end;
                    before[i + 1] = cost_of({ along.first, end }, seen |= here);
                }
                seen = 0;
                for (int i = along.last, begin = i; i > along.first; i--) {
                    const uint64_t here = lines[axis][i] & across;
                    begin = here ? i : begin;
                    if (const float saves = whole - before[i] - cost_of({ begin, along.last }, seen |= here); saves > out.saves) {
                        out.saves = saves;
                        out.axis = axis;
                        out.cut = i;
                    }
                }
            }
            return out;
        }

        void find(t_region* region) const { // the rectangles around all of it. they don't overlap
            t_part parts[t_region::most] = { part({}, {}) };
            int n = 1;
            while (n < t_region::most) {
                int best = 0;
                for (int i = 1; i < n; i++)
                    if (parts[i].saves > parts[best].saves)
                        best = i;
                const t_part p = parts[best];
                if (p.saves <= 0.f)
                    break;
                t_span first = p.spans[p.axis], second = first;
                first.last = p.cut - 1;
                second.first = p.cut;
                parts[best] = p.axis == 0 ? part(first, p.spans[1]) : part(p.spans[0], first);
                parts[n++] = p.axis == 0 ? part(second, p.spans[1]) : part(p.spans[0], second);
            }
            for (int i = 0; i < n; i++)
                region->rects[i] = rect(parts[i]);
            region->count = n;
        }
    };
}
static t_marks marks;
static t_rect all_of_it; // the window
static int reported = 0; // parts of this frame

static void report(const t_rect& area) { // in framebuffer pixels
    if (++reported <= t_region::most || std::isnan(area.min.x + area.min.y + area.max.x + area.max.y)) {
        found.add(area);
        if (found.pixels() > enough)
            found.whole = true;
        return;
    }
    t_rect part = area;
    part.clip_inside(all_of_it);
    if (part.min.x < part.max.x && part.min.y < part.max.y)
        marks.add(part);
    if (marks.count > marks.all * 9 / 10)
        found.whole = true;
}

static void report_marks() { // whoever looks at what was found needs them in there
    if (marks.count == 0 || found.whole)
        return;
    found.clip(all_of_it);
    for (int i = 0; i < found.count; i++)
        marks.add(found.rects[i]);
    marks.find(&found);
    marks.clear(all_of_it.max);
    if (found.pixels() > enough)
        found.whole = true;
}

static t_rect to_pixels(const t_rect& area) { // the ones it touches
    const t_vec2 scale = celosia::ui::framebuffer_scale;
    return t_rect(floorf(area.min.x * scale.x), floorf(area.min.y * scale.y), ceilf(area.max.x * scale.x), ceilf(area.max.y * scale.y));
}

static void look_up_textures(const t_draw_data* data) {
    textures.clear();
    own_drawing = false;
    const auto add = [](celosia::t_texture texture) {
        if (texture && (textures.empty() || textures.back().first != texture))
            textures.push_back({ texture, celosia::platform::texture_version(texture) });
    };
    for (int n = 0; n < data->lists.size(); n++)
        for (const t_draw& command : data->lists[n]->draws) {
            add(command.texture);
            own_drawing |= command.callback && command.callback != celosia::platform::draw_effect && command.callback != reset_drawing;
        }
    for (const effects::t_command& command : effects::commands)
        for (const celosia::t_texture texture : command.textures)
            add(texture);

    repainted.clear();
    if (textures == before.textures)
        return;
    size_t at = 0; // they're mostly in the same order
    for (const auto& now : textures)
        for (size_t i = 0; i < before.textures.size(); i++, at = at + 1 < before.textures.size() ? at + 1 : 0)
            if (before.textures[at].first == now.first) {
                if (before.textures[at].second != now.second)
                    repainted.push_back(now.first);
                break;
            }
}

static bool is_repainted(celosia::t_texture texture) {
    return !repainted.empty() && std::find(repainted.begin(), repainted.end(), texture) != repainted.end();
}

static bool same_effect(int last, int now) { // by where it is in each frame's, -1 for none
    if (last < 0 || now < 0)
        return last == now;
    const effects::t_command& a = before.effects[last], & b = effects::commands[now];
    if (a.shader != b.shader || a.floats != b.floats || a.reach != b.reach || a.level != b.level)
        return false;
    for (int i = 0; i < effects::max_textures; i++)
        if (a.textures[i] != b.textures[i] || is_repainted(b.textures[i]))
            return false;
    return !memcmp(&before.constants[a.first], &effects::constants[b.first], a.floats * sizeof(float));
}

static bool same_command(const t_draw& a, const t_draw& b) {
    return a.clip == b.clip && a.texture == b.texture && a.vertex == b.vertex && a.index == b.index && a.count == b.count &&
        a.callback == b.callback && a.data == b.data;
}

static bool same_list(const t_list& a, const t_drawlist& b) {
    if (a.vertices.size() != (size_t)b.vertices.size() || a.indices.size() != (size_t)b.indices.size() || a.commands.size() != (size_t)b.draws.size())
        return false;
    for (int i = 0; i < b.draws.size(); i++)
        if (!same_command(a.commands[i], b.draws[i]))
            return false;
    return (a.vertices.empty() || !memcmp(a.vertices.data(), b.vertices.data(), a.vertices.size() * sizeof(t_vertex))) &&
        (a.indices.empty() || !memcmp(a.indices.data(), b.indices.data(), a.indices.size() * sizeof(t_index)));
}

// what the effects are given is the same, or it's only that time went on for the ones that move
static bool same_effects(bool but_for_the_time) {
    if (before.effects.size() != effects::commands.size() || before.constants.size() != effects::constants.size() || before.batch.size() != effects::batch.size() || before.moving.size() != effects::moving.size())
        return false;
    for (size_t i = 0; i < effects::commands.size(); i++) {
        const effects::t_command& a = before.effects[i], & b = effects::commands[i];
        if (a.shader != b.shader || a.first != b.first || a.floats != b.floats || a.reach != b.reach || a.level != b.level || memcmp(a.textures, b.textures, sizeof(a.textures)))
            return false;
    }
    for (size_t i = 0; i < effects::moving.size(); i++)
        if (before.moving[i].batched != effects::moving[i].batched || before.moving[i].at != effects::moving[i].at)
            return false;
    const auto same = [&](const float* a, const float* b, size_t count, bool batched) {
        size_t from = 0;
        if (but_for_the_time)
            for (const effects::t_moving& time : effects::moving) // in the order they're in there
                if (time.batched == batched) {
                    if (memcmp(a + from, b + from, (time.at - from) * sizeof(float)))
                        return false;
                    from = (size_t)time.at + 1;
                }
        return from >= count || !memcmp(a + from, b + from, (count - from) * sizeof(float));
    };
    return same(before.constants.data(), effects::constants.data(), effects::constants.size(), false) &&
        same((const float*)before.batch.data(), (const float*)effects::batch.data(), effects::batch.size() * (sizeof(effects::t_batched) / sizeof(float)), true);
}

// the batched effects are looked up by their number. one more in between changes the numbers of all that follow, so the last
// frame's get the ones they have now, and what's gone or looks different gets one that nothing has
static void rename_batch() {
    const auto same = [](const effects::t_batched& a, const effects::t_batched& b) { return !memcmp(&a, &b, sizeof(a)); };
    const std::vector<effects::t_batched>& last = before.batch, & now = effects::batch;
    static std::vector<int> names;
    names.assign(last.size(), -1);
    int tries = 400; // when everything's different it isn't worth much
    for (size_t i = 0, j = 0; i < last.size() && j < now.size(); ) {
        if (same(last[i], now[j])) {
            names[i++] = (int)j++;
            continue;
        }
        size_t skip_last = 1, skip_now = 1;
        for (size_t skip = 1; skip <= 16 && tries > 0; skip++, tries--) {
            const bool has_last = i + skip < last.size(), has_now = j + skip < now.size();
            if (has_last && has_now && same(last[i + skip], now[j + skip])) {
                skip_last = skip_now = skip;
                break;
            }
            if (has_now && same(last[i], now[j + skip])) {
                skip_last = 0, skip_now = skip;
                break;
            }
            if (has_last && same(last[i + skip], now[j])) {
                skip_last = skip, skip_now = 0;
                break;
            }
        }
        i += skip_last;
        j += skip_now;
    }

    t_list* list = nullptr;
    for (size_t i = 0; i < names.size(); i++) {
        if (names[i] == (int)i)
            continue;
        const effects::t_quad& quad = before.quads[i];
        for (int n = 0; n < before.count && (!list || list->from != quad.list); n++)
            list = &before.lists[n];
        if (!list || list->from != quad.list || (size_t)quad.vertex + 4 > list->vertices.size()) // it was in one that didn't show
            continue;
        for (int corner = 0; corner < 4; corner++)
            list->vertices[quad.vertex + corner].uv.x = names[i] < 0 ? -FLT_MAX : effects::batched_uv + (float)names[i];
        list->renamed = true;
    }
}

namespace {
    struct t_side { // of the comparison: a draw list, and how far it got
        const t_vertex* vertices = nullptr;
        const t_index* indices = nullptr;
        const t_draw* commands = nullptr;
        int vertex_count = 0, command_count = 0;
        int command = -1;     // the draw it's at
        int at = 0, end = 0;  // the indices that are left of it
        int effect = -1;      // it's drawn with, by where it is in the frame's

        t_side() = default;
        t_side(const t_vertex* vertices, int vertex_count, const t_index* indices, const t_draw* commands, int command_count)
            : vertices(vertices), indices(indices), commands(commands), vertex_count(vertex_count), command_count(command_count) {
            next();
        }
        bool left() const { return at < end; }
        const t_draw& draw() const { return commands[command]; }
        int vertex(int index) const { return (int)(draw().vertex + indices[at + index]); }

        void next() {
            for (command++; command < command_count; command++) {
                const t_draw& c = commands[command];
                if (c.callback == celosia::platform::draw_effect)
                    effect = (int)(intptr_t)c.data;
                else if (c.callback)
                    effect = -1;
                else if (c.count > 0) {
                    at = (int)c.index;
                    end = at + (int)c.count;
                    return;
                }
            }
            at = end = 0;
        }
    };

    struct t_run { // vertices that both have
        int last, now, count;
    };
}
static std::vector<t_run> runs;

static int count_same(const t_vertex* a, const t_vertex* b, int count) { // up to the first that's different
    int i = 0;
    for (const int block : { 64, 8, 1 })
        while (i + block <= count && !memcmp(a + i, b + i, block * sizeof(t_vertex)))
            i += block;
    return i;
}

static bool same_from(const t_vertex* a, int a_count, const t_vertex* b, int b_count) { // a few in a row, or up to the end of both
    const int few = 4;
    return a_count >= few && b_count >= few ? !memcmp(a, b, few * sizeof(t_vertex)) : a_count == b_count && !memcmp(a, b, a_count * sizeof(t_vertex));
}

// both are at a vertex that's different: how many each has until they go on the same. false when that isn't close
static bool find_same(const t_vertex* a, int a_count, const t_vertex* b, int b_count, int* a_skip, int* b_skip) {
    for (int i = 1; i < smaller(smaller(a_count, b_count), 64); i++) // most often there are as many, in another color or place
        if (same_from(a + i, a_count - i, b + i, b_count - i)) {
            *a_skip = *b_skip = i;
            return true;
        }
    static int16_t places[2048];
    const auto place = [](const t_vertex& v) {
        uint64_t pos, uv;
        memcpy(&pos, &v.pos, sizeof(pos));
        memcpy(&uv, &v.uv, sizeof(uv));
        const uint64_t hash = ((pos * 0x9E3779B97F4A7C15ull) ^ uv ^ v.color) * 0x9E3779B97F4A7C15ull;
        return (int)(hash >> 53);
    };
    for (const int window : { 64, 1024 }) {
        if (window > 64 && wide-- <= 0)
            break;
        memset(places, -1, sizeof(places));
        for (int i = smaller(a_count, window) - 1; i >= 0; i--)
            places[place(a[i])] = (int16_t)i;
        int least = INT_MAX;
        for (int j = 0; j < smaller(b_count, window) && j < least; j++) {
            const int i = places[place(b[j])];
            if (i >= 0 && i + j < least && same_from(a + i, a_count - i, b + j, b_count - j)) {
                least = i + j;
                *a_skip = i;
                *b_skip = j;
            }
        }
        if (least < INT_MAX)
            return true;
    }
    return false;
}

static void find_runs(const t_side& last, const t_side& now) {
    runs.clear();
    int i = 0, j = 0;
    while (i < last.vertex_count && j < now.vertex_count) {
        const int same = count_same(last.vertices + i, now.vertices + j, smaller(last.vertex_count - i, now.vertex_count - j));
        if (same > 0)
            runs.push_back({ i, j, same });
        i += same;
        j += same;
        int skip_last = 0, skip_now = 0;
        if (i >= last.vertex_count || j >= now.vertex_count)
            break;
        if (find_same(last.vertices + i, last.vertex_count - i, now.vertices + j, now.vertex_count - j, &skip_last, &skip_now)) {
            i += skip_last;
            j += skip_now;
            continue;
        }
        int tail = 0; // too much of it is different, but the end can be the same
        while (tail < smaller(last.vertex_count - i, now.vertex_count - j) && !memcmp(&last.vertices[last.vertex_count - 1 - tail], &now.vertices[now.vertex_count - 1 - tail], sizeof(t_vertex)))
            tail++;
        if (tail > 0)
            runs.push_back({ last.vertex_count - tail, now.vertex_count - tail, tail });
        break;
    }
}

static t_rect pending; // changed triangles next to each other, in units
static bool any_pending = false;

static void report_pending() {
    if (any_pending)
        report(to_pixels(pending));
    any_pending = false;
}

// the triangle the side is at has changed, and so have the ones after it whose first vertex is one of those from there up to there. it's behind them after that
static void changed_triangles(t_side& side, int from, int to) {
    const t_vertex* const vertices = side.vertices + side.draw().vertex;
    const t_index* index = side.indices + side.at, * const end = side.indices + side.end;
    const t_rect& clip = side.draw().clip;
    const bool several = from < to;
    from -= (int)side.draw().vertex;
    to -= (int)side.draw().vertex;
    do {
        const bool quad = several && index + 6 <= end && index[3] == index[0] && index[4] == index[2]; // two at once, text is made of them
        const t_vec2 a = vertices[index[0]].pos, b = vertices[index[1]].pos, c = vertices[index[2]].pos, d = quad ? vertices[index[5]].pos : c;
        const t_rect area(larger(smaller(smaller(a.x, b.x), smaller(c.x, d.x)), clip.min.x), larger(smaller(smaller(a.y, b.y), smaller(c.y, d.y)), clip.min.y),
            smaller(larger(larger(a.x, b.x), larger(c.x, d.x)), clip.max.x), smaller(larger(larger(a.y, b.y), larger(c.y, d.y)), clip.max.y));
        index += quad ? 6 : 3;
        if (area.min.x >= area.max.x || area.min.y >= area.max.y || (any_pending && pending.contains(area)))
            continue;
        if (any_pending) {
            const t_rect joined(smaller(pending.min.x, area.min.x), smaller(pending.min.y, area.min.y), larger(pending.max.x, area.max.x), larger(pending.max.y, area.max.y));
            if (cost(joined) <= cost(pending) + cost(area)) {
                pending = joined;
                continue;
            }
            report_pending();
        }
        pending = area;
        any_pending = true;
    } while (index < end && (int)index[0] >= from && (int)index[0] < to);
    side.at = (int)(index - side.indices);
}

static bool reads_backdrop(int effect) { return effect >= 0 && (effects::commands[effect].shader->uses & effects::uses_backdrop); }

// both sides are at glass that's the same: it still changes where something did behind it
static void same_behind(const t_draw_data* data, const t_drawlist* list, int callback, int last_effect) {
    const int effect = (int)(intptr_t)list->draws[callback].data;
    if (effect == last_glass) // another draw of it
        return;
    last_glass = effect;
    report_pending();
    report_marks();
    const celosia::core::drawing::t_sight sight = celosia::core::drawing::sight(data, list, callback);
    t_region& lost = celosia::core::changes::lost[effect];
    lost = lost_before[last_effect];
    const t_region under = found;
    for (int i = 0; i < under.count; i++)
        if (under.rects[i].overlaps(sight.needed)) {
            t_rect part = under.rects[i];
            part.clip(sight.needed);
            lost.add(part, true);
            report(sight.seen_from(part));
        }
}

static void new_behind(int effect) { // there's none of it in the backdrop
    if (reads_backdrop(effect))
        celosia::core::changes::lost[effect] = { .whole = true };
}

static void compare(const t_draw_data* data, const t_list* last_list, const t_drawlist* now_list) { // either can be null
    t_side last, now;
    if (last_list)
        last = t_side(last_list->vertices.data(), (int)last_list->vertices.size(), last_list->indices.data(), last_list->commands.data(), (int)last_list->commands.size());
    if (now_list)
        now = t_side(now_list->vertices.data(), now_list->vertices.size(), now_list->indices.data(), now_list->draws.data(), now_list->draws.size());
    find_runs(last, now);

    bool alike = false; // the two draws, only their shapes can be different
    const auto look = [&] {
        alike = last.left() && now.left() && last.draw().clip == now.draw().clip && last.draw().texture == now.draw().texture &&
            !is_repainted(now.draw().texture) && same_effect(last.effect, now.effect);
        if (alike && reads_backdrop(now.effect)) {
            int callback = now.command;
            while (!now_list->draws[callback].callback)
                callback--;
            same_behind(data, now_list, callback, last.effect);
        }
    };
    look();

    size_t run = 0; // the one the sides are in, they go up with them
    const auto find_run = [&](int vertex, int t_run::* from) -> const t_run* {
        while (run + 1 < runs.size() && vertex >= runs[run + 1].*from)
            run++;
        while (run > 0 && vertex < runs[run].*from)
            run--;
        return run < runs.size() && vertex >= runs[run].*from && vertex < runs[run].*from + runs[run].count ? &runs[run] : nullptr;
    };
    const auto changed = [&](t_side& side, int t_run::* from) { // its triangle, and the next ones with vertices the other side doesn't have either
        const int vertex = side.vertex(0);
        int first = vertex, end = vertex; // of those
        if (!find_run(vertex, from)) {
            const bool behind = run < runs.size() && vertex >= runs[run].*from;
            first = behind ? runs[run].*from + runs[run].count : 0;
            end = behind ? (run + 1 < runs.size() ? runs[run + 1].*from : side.vertex_count) : runs.empty() ? side.vertex_count : runs[0].*from;
        }
        changed_triangles(side, first, end);
        if (!side.left()) {
            side.next();
            look();
        }
    };

    while (last.left() || now.left()) {
        if (found.whole)
            return;
        const t_run* r = last.left() ? find_run(last.vertex(0), &t_run::last) : nullptr;
        if (alike && r) { // most of them are the same, so they're looked at in blocks
            constexpr int block = 48;
            const int first = r->last - (int)last.draw().vertex; // the lowest index that's in the run
            const int shift = r->now - (int)now.draw().vertex - first;
            const int count = smaller(last.end - last.at, now.end - now.at);
            int same = 0;
            for (; same + block <= count; same += block) {
                const t_index* const a = last.indices + last.at + same, * const b = now.indices + now.at + same;
                unsigned int different = 0;
                for (int k = 0; k < block; k++)
                    different |= (unsigned int)((int)b[k] - (int)a[k] - shift) | (unsigned int)((unsigned int)((int)a[k] - first) >= (unsigned int)r->count);
                if (different)
                    break;
            }
            if (same > 0) {
                last.at += same;
                now.at += same;
                const bool last_done = !last.left(), now_done = !now.left();
                if (last_done) last.next();
                if (now_done) now.next();
                if (last_done || now_done) look();
                continue;
            }
        }
        int goes_to[3] = {}; // the last one's corners in the frame now
        bool last_there = last.left(), now_there = now.left();
        for (int corner = 0; corner < 3 && last_there; corner++) {
            const int vertex = last.vertex(corner);
            const t_run* const with = find_run(vertex, &t_run::last);
            last_there = with != nullptr;
            goes_to[corner] = with ? vertex - with->last + with->now : -1;
        }
        if (last.left() && !last_there) { // it's gone
            changed(last, &t_run::last);
            continue;
        }
        for (int corner = 0; corner < 3 && now_there; corner++)
            now_there = find_run(now.vertex(corner), &t_run::now) != nullptr;
        if (now.left() && (!now_there || !last.left())) { // it's new
            new_behind(now.effect);
            changed(now, &t_run::now);
            continue;
        }
        // on with both, comparing how they look once
        const bool now_left = now.left();
        if (now_left && alike && goes_to[0] == now.vertex(0) && goes_to[1] == now.vertex(1) && goes_to[2] == now.vertex(2)) {
            last.at += 3;
            now.at += 3;
        }
        else {
            changed_triangles(last, 0, 0);
            if (now_left) {
                new_behind(now.effect);
                changed_triangles(now, 0, 0);
            }
        }
        const bool last_done = !last.left(), now_done = now_left && !now.left();
        if (last_done) last.next();
        if (now_done) now.next();
        if (last_done || now_done) look();
    }
    report_pending();
}

static void compare_same(const t_draw_data* data, const t_drawlist* list) { // it didn't change itself, only what's behind its glass can have
    for (int i = 0; i < list->draws.size() && !found.whole; i++) {
        const t_draw& command = list->draws[i];
        if (command.callback != celosia::platform::draw_effect)
            continue;
        const int effect = (int)(intptr_t)command.data;
        if (reads_backdrop(effect))
            same_behind(data, list, i, effect);
    }
}

static bool uses_changed(const t_drawlist* list) { // an effect that's not the same, or a texture
    if (!repainted.empty())
        return true;
    for (const t_draw& command : list->draws)
        if (command.callback == celosia::platform::draw_effect && !same_effect((int)(intptr_t)command.data, (int)(intptr_t)command.data))
            return true;
    return false;
}

template<class T, class List> static void copy(std::vector<T>& to, const List& from) { // with room for some more, what grows a little in each frame doesn't take other memory in each then
    if ((size_t)from.size() > to.capacity()) {
        to.clear();
        to.reserve((size_t)from.size() * 3 / 2);
    }
    to.assign(from.begin(), from.end());
}

static void remember(const t_draw_data* data, const std::vector<int>& partners, const std::vector<char>& same) {
    static std::vector<t_list> lists;
    if (lists.size() < partners.size())
        lists.resize(partners.size());
    for (int n = 0; n < data->lists.size(); n++) {
        if (partners[n] >= 0)
            std::swap(lists[n], before.lists[partners[n]]);
        if (same[n] && !lists[n].renamed)
            continue;
        const t_drawlist* list = data->lists[n];
        t_list& kept = lists[n];
        kept.from = list;
        copy(kept.vertices, list->vertices);
        copy(kept.indices, list->indices);
        copy(kept.commands, list->draws);
        kept.renamed = false;
    }
    std::swap(before.lists, lists);
    before.count = (int)partners.size();
    before.size = data->size;
    before.scale = data->scale;
    std::swap(before.textures, textures);
    before.effects = effects::commands;
    before.constants = effects::constants;
    before.batch = effects::batch;
    before.quads = effects::batch_quads;
    before.moving = effects::moving;
    before.own_drawing = own_drawing;
}

celosia::core::changes::e_found celosia::core::changes::find() {
    const t_draw_data* const data = core::draw_data();
    if (compared) // it was already
        return nothing;
    compared = true;
    if (before.size != data->size || before.scale != data->scale)
        known = false;

    // which of the last frame's lists each one was
    static std::vector<int> partners;
    static std::vector<char> same;
    partners.assign(data->lists.size(), -1);
    same.assign(data->lists.size(), 0);
    look_up_textures(data);
    bool all_same = known && before.count == data->lists.size() && textures == before.textures;
    for (int n = 0, from = 0; n < data->lists.size() && (known || before.count > 0); n++) {
        for (int i = from; i < before.count && partners[n] < 0; i++)
            if (before.lists[i].from == data->lists[n])
                partners[n] = i;
        if (partners[n] >= 0) {
            from = partners[n] + 1;
            same[n] = same_list(before.lists[partners[n]], *data->lists[n]);
        }
        all_same = all_same && same[n];
    }
    if (all_same && same_effects(false))
        return nothing;
    const e_found what = all_same && same_effects(true) ? times : something;

    found.clear();
    std::swap(lost_before, lost);
    lost_before.resize(before.effects.size(), { .whole = true });
    lost.assign(effects::commands.size(), { .whole = true });
    last_glass = -1;
    any_pending = false;
    wide = 16;
    all_of_it = t_rect(t_vec2(0.f, 0.f), floored(data->size * data->scale + t_vec2(0.5f, 0.5f)));
    enough = all_of_it.area() * nearly_all;
    reported = 0;
    marks.clear(all_of_it.max);
    found.whole = !known || !only || own_drawing || before.own_drawing;
    if (!found.whole) {
        rename_batch();
        int last = 0;
        for (int n = 0; n < data->lists.size() && !found.whole; n++) {
            for (; partners[n] >= 0 && last < partners[n]; last++) // gone
                compare(data, &before.lists[last], nullptr);
            const t_list* const partner = partners[n] >= 0 ? &before.lists[partners[n]] : nullptr;
            if (same[n] && !partner->renamed && !uses_changed(data->lists[n]))
                compare_same(data, data->lists[n]);
            else
                compare(data, partner, data->lists[n]);
            last = partner ? partners[n] + 1 : last;
        }
        for (; last < before.count && !found.whole; last++)
            compare(data, &before.lists[last], nullptr);
    }
    report_marks();
    found.clip(all_of_it); // the rest doesn't show
    undrawn.add(found);
    remember(data, partners, same);
    known = true;
    return what;
}

void celosia::core::changes::forget() { known = compared = false; }
void celosia::core::changes::new_frame() { compared = false; }

const t_region& celosia::core::changes::to_draw() {
    if (!compared) { // it's shown without having been looked at
        forget();
        undrawn.whole = true;
    }
    return undrawn;
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, before, known, compared, celosia::core::changes::undrawn, celosia::core::changes::lost);
