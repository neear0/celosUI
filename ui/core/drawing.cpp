#include "../ui.h"

// a frame is drawn as a whole or in parts. what's outside of them stays as it is, both renderers draw into an image that always has
// the last frame and copy what's new from there to the window. glass is what makes that difficult: it shows what's under it, which
// is copied out of the frame into the backdrop before it's drawn. the backdrop keeps those copies, so as long as nothing changed
// behind it glass can be drawn again without another one. where something did, or the copy for other glass went over it, it's only
// that part that has to be copied and blurred again. the image has the finished glass there by now, so all that's under it is drawn
// again as well

using celosia::core::changes::t_region;
using celosia::core::drawing::t_sight;
using celosia::core::drawing::t_copy;
using celosia::core::drawing::region;
namespace effects = celosia::effects;

static t_rect drawn_area(const t_draw_data* data, const t_drawlist* list, const t_draw& command) { // what a draw covers, in framebuffer pixels
    t_rect area(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    const t_vertex* vertices = list->vertices.data() + command.vertex;
    const t_index* indices = list->indices.data() + command.index;
    for (unsigned int i = 0; i < command.count; i++)
        area.add(vertices[indices[i]].pos);
    area.clip_inside(command.clip);
    return t_rect(area.min * data->scale, area.max * data->scale);
}

static bool is_rect(const t_drawlist* list, const t_draw& command) { // the draw is one, straight up
    if (command.count != 6)
        return false;
    const t_vertex* vertices = list->vertices.data() + command.vertex;
    const t_index* indices = list->indices.data() + command.index;
    const t_vec2 a = vertices[indices[0]].pos, b = vertices[indices[1]].pos, c = vertices[indices[2]].pos, d = vertices[indices[5]].pos;
    return indices[3] == indices[0] && indices[4] == indices[2] && b == t_vec2(c.x, a.y) && d == t_vec2(a.x, c.y);
}

static t_rect widened(t_rect rect, float by, const t_rect& to) { // to whole pixels, not past to
    rect.expand(by);
    rect.clip(to);
    return t_rect(floorf(rect.min.x), floorf(rect.min.y), ceilf(rect.max.x), ceilf(rect.max.y));
}

t_rect t_sight::looks_at(const t_rect& part) const {
    t_rect own = part;
    own.clip(area);
    return widened(own, reach, needed);
}

t_rect t_sight::seen_from(const t_rect& part) const { return widened(part, reach, area); }

t_sight celosia::core::drawing::sight(const t_draw_data* data, const t_drawlist* list, int callback) {
    const effects::t_command& effect = effects::commands[(size_t)(intptr_t)list->draws[callback].data];
    t_rect area(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    int draws = 0;
    bool straight = true;
    for (int k = callback + 1; k < list->draws.size() && !list->draws[k].callback; k++) // up to the next callback, it's what the effect draws
        if (list->draws[k].count > 0) {
            area.add(drawn_area(data, list, list->draws[k]));
            straight = straight && draws++ == 0 && is_rect(list, list->draws[k]);
        }
    if (area.width() <= 0.f || area.height() <= 0.f)
        return {};

    t_sight out = { area };
    if (!(effect.shader->uses & effects::uses_backdrop))
        return out;
    const t_rect frame(t_vec2(0.f, 0.f), floored(data->size * data->scale + t_vec2(0.5f, 0.5f)));
    out.needed = frame;
    if (effect.reach < FLT_MAX) {
        out.needed = area;
        out.needed.expand(effect.reach + 2.f); // and what linear filtering touches
        out.needed.min = floored(out.needed.min);
        out.needed.max = floored(out.needed.max + t_vec2(1.f, 1.f));
        out.needed.clip_inside(frame);
    }
    out.reach = effect.level > 0 ? effect.reach + 2.f : FLT_MAX; // a shader of an app's own says how far it looks past its shape, not from where
    if (effect.level > 0) { // the shape and what sampling the level reaches past it
        const float margin = (float)(2 << effect.level);
        out.soft = t_rect(floored(area.min - t_vec2(margin, margin)), floored(area.max + t_vec2(margin, margin)));
        out.soft.clip_inside(frame);
        if (straight) // the built-in one, a shader of an app's own may leave out pixels
            out.covers = t_rect(ceilf(area.min.x), ceilf(area.min.y), floorf(area.max.x), floorf(area.max.y));
    }
    return out;
}

static bool same_blur(const effects::t_command& a, const effects::t_command& b) { // one blurred frame does for both
    constexpr size_t radius = offsetof(effects::t_constants, params) / sizeof(float) + 1;
    return a.level == b.level && effects::constants[a.first + radius] == effects::constants[b.first + radius];
}

namespace {
    struct t_glass { // an effect that reads the backdrop
        int effect;
        int at;    // how many of the frame's commands come before it
        int group; // one copy does for all of it
        t_sight sight;
        t_region lost; // where the backdrop has something else than what's behind it, while the copies are planned
        bool drawn;
    };
}
static t_buffer<t_glass> glass;   // in the order it's drawn
static std::vector<char> shows;   // for each of effects::commands: some of it is in the region
static int from[t_region::most];  // for each part of the region: how many of the frame's commands come before the first that shows in it. what's under glass doesn't
static int before[t_region::most]; // and which of the commands that one has to be before, because something is copied there

static bool is_drawn(const t_rect& area, int at) {
    for (int r = 0; r < region.count; r++)
        if (at >= from[r] && region.rects[r].overlaps(area))
            return true;
    return false;
}

// a copy interrupts drawing. so glass shares one with the glass before it when nothing was drawn since where it looks, the picture
// stays exactly the same
static void find_glass(const t_draw_data* data, const t_rect& frame) {
    static t_buffer<t_rect> drawn; // since the group's first
    drawn.clear();
    glass.clear();
    int group = -1, blur = -1, at = 0; // blur: the first one in the group
    for (int n = 0; n < data->lists.size(); n++) {
        const t_drawlist* list = data->lists[n];
        for (int i = 0; i < list->draws.size(); i++, at++) {
            const t_draw& command = list->draws[i];
            if (!command.callback) {
                if (group >= 0 && command.count > 0)
                    drawn.push_back(drawn_area(data, list, command));
                continue;
            }
            const int index = (int)(intptr_t)command.data;
            if (command.callback != celosia::platform::draw_effect || !(effects::commands[index].shader->uses & effects::uses_backdrop))
                continue;
            t_sight sight = celosia::core::drawing::sight(data, list, i);
            sight.needed.clip_inside(frame);
            sight.soft.clip_inside(frame);
            if (sight.needed.width() <= 0.f || sight.needed.height() <= 0.f)
                continue;
            const effects::t_command& effect = effects::commands[index];
            bool share = group >= 0 && (effect.level == 0 || blur < 0 || same_blur(effects::commands[blur], effect));
            for (int k = 0; share && k < drawn.size(); k++)
                share = !drawn[k].overlaps(sight.needed);
            if (!share) {
                group++;
                blur = -1;
                drawn.clear();
            }
            if (effect.level > 0 && blur < 0)
                blur = index;
            glass.push_back({ index, at, group, sight });
        }
    }
}

// what the frame's commands draw in there from that one on, a rectangle around all of it
static t_rect drawn_since(const t_draw_data* data, int since, const t_rect& there) {
    t_rect out(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    const t_rect units(there.min / data->scale, there.max / data->scale);
    int at = 0;
    for (int n = 0; n < data->lists.size(); at += data->lists[n++]->draws.size()) {
        const t_drawlist* list = data->lists[n];
        for (int i = larger(since - at, 0); i < list->draws.size(); i++) {
            const t_draw& command = list->draws[i];
            t_rect clip = units;
            clip.clip(command.clip);
            if (command.callback || clip.min.x >= clip.max.x || clip.min.y >= clip.max.y)
                continue;
            const t_vertex* vertices = list->vertices.data() + command.vertex;
            const t_index* index = list->indices.data() + command.index;
            for (const t_index* const end = index + command.count; index < end; index += 3) {
                const t_vec2 a = vertices[index[0]].pos, b = vertices[index[1]].pos, c = vertices[index[2]].pos;
                const t_rect triangle(smaller(smaller(a, b), c), larger(larger(a, b), c));
                if (triangle.overlaps(clip)) {
                    t_rect part = triangle;
                    part.clip(clip);
                    out.add(part);
                }
            }
        }
    }
    return out.min.x < out.max.x && out.min.y < out.max.y ? widened(t_rect(out.min * data->scale, out.max * data->scale), 0.f, there) : t_rect();
}

// the copy for the glass from begin to end, when any of it is drawn that needs it. it's taken from the image, that has it from the
// frame before where nothing is drawn after it. everywhere else what's under the glass has to be drawn again: false when
// that's more than there was to draw
static bool plan_copy(const t_draw_data* data, int begin, int end) {
    t_copy copy;
    int first = -1; // it's made before that one, nothing that any of them looks at was drawn since the first
    for (int k = begin; k < end; k++) {
        const t_glass& g = glass[k];
        if (!g.drawn)
            continue;
        if (first < 0)
            first = k;
        for (int r = 0; r < region.count; r++) {
            if (g.at < from[r] || !region.rects[r].overlaps(g.sight.area))
                continue;
            const t_rect looks_at = g.sight.looks_at(region.rects[r]);
            for (int l = 0; l < g.lost.count; l++) {
                t_rect part = g.lost.rects[l];
                if (!part.overlaps(looks_at))
                    continue;
                part.clip(looks_at);
                copy.parts.add(part.overlaps(g.sight.area) ? g.lost.rects[l] : part, true); // in the glass it's drawn again too because of that, and looks further. it ends with all of it
            }
        }
    }
    if (copy.parts.empty())
        return true;

    t_region again;
    for (int i = 0; i < copy.parts.count; i++)
        if (!region.contains(copy.parts.rects[i]))
            again.add(drawn_since(data, glass[first].at, copy.parts.rects[i]), true);
    bool settled = true;
    for (int i = 0; i < again.count; i++)
        if (!region.contains(again.rects[i])) {
            region.add(again.rects[i]);
            std::fill(std::begin(before), std::end(before), INT_MAX); // they're other parts now
            settled = false;
        }
    for (int r = 0; r < region.count && settled; r++)
        if (from[r] > 0 && from[r] >= glass[first].at && copy.parts.overlaps(region.rects[r])) { // with 0 it's all drawn already, also when the glass is the frame's very first thing
            before[r] = glass[first].at;
            settled = false;
        }
    if (!settled)
        return false;

    for (int k = begin; k < end; k++) {
        t_glass& g = glass[k];
        if (!g.drawn)
            continue;
        if (effects::commands[g.effect].level > 0) {
            copy.soften = copy.soften < 0 ? g.effect : copy.soften;
            for (int i = 0; i < copy.parts.count; i++)
                copy.soft.add(widened(copy.parts.rects[i], g.sight.reach, g.sight.soft), true);
        }
        for (int l = g.lost.count - 1; l >= 0; l--)
            if (copy.parts.contains(g.lost.rects[l]))
                g.lost.rects[l] = g.lost.rects[--g.lost.count];
    }
    t_region written = copy.parts; // the other glass can't use that anymore, in any of the levels
    written.add(copy.soft, true);
    const float size = copy.soften < 0 ? 0.f : (float)(1 << effects::commands[copy.soften].level); // of the last level's pixels
    for (int k = 0; k < glass.size(); k++)
        for (int i = 0; i < written.count && (k < begin || k >= end); i++)
            glass[k].lost.add(widened(written.rects[i], size, glass[k].sight.needed), true);
    effects::commands[glass[first].effect].copy = (int)celosia::core::drawing::copies.size();
    celosia::core::drawing::copies.push_back(copy);
    return true;
}

static bool plan_copies(const t_draw_data* data, const t_rect& frame) { // for all of the glass in the region. false when it has to begin again with more in it
    if (region.whole || region.pixels() > frame.area() * celosia::core::changes::nearly_all) {
        region.whole = true;
        region.count = 1;
        region.rects[0] = frame;
    }
    for (int r = 0; r < region.count; r++) {
        from[r] = 0;
        for (const t_glass& g : glass)
            if (!region.whole && g.at < before[r] && g.sight.covers.contains(region.rects[r]))
                from[r] = g.at;
    }
    const std::vector<t_region>& lost = celosia::core::changes::lost;
    for (t_glass& g : glass) {
        if (region.whole || lost.size() != effects::commands.size() || lost[g.effect].whole) {
            g.lost.clear();
            g.lost.add(g.sight.needed);
        }
        else
            g.lost = lost[g.effect];
        g.drawn = is_drawn(g.sight.area, g.at);
    }
    celosia::core::drawing::copies.clear();
    for (effects::t_command& command : effects::commands)
        command.copy = -1;
    for (int begin = 0, end = 0; begin < glass.size(); begin = end) {
        while (end < glass.size() && glass[end].group == glass[begin].group)
            end++;
        if (!plan_copy(data, begin, end))
            return false;
    }
    return true;
}

static void find_shown_effects(const t_draw_data* data) {
    shows.assign(effects::commands.size(), 0);
    for (const t_glass& g : glass)
        shows[g.effect] = g.drawn;
    int at = 0;
    for (int n = 0; n < data->lists.size(); n++) {
        const t_drawlist* list = data->lists[n];
        for (int i = 0; i < list->draws.size(); i++, at++)
            if (list->draws[i].callback == celosia::platform::draw_effect)
                if (const int index = (int)(intptr_t)list->draws[i].data; !(effects::commands[index].shader->uses & effects::uses_backdrop))
                    shows[index] = is_drawn(celosia::core::drawing::sight(data, list, i).area, at);
    }
}

static void make_steps(const t_draw_data* data) {
    using celosia::core::drawing::steps;
    steps.clear();
    int at = 0;
    unsigned int first_index = 0, first_vertex = 0; // the list's
    bool hidden = false; // the effect doesn't show, what it draws is left out along with it
    bool changed = false; // a callback did something, reset_drawing has to undo it
    for (int n = 0; n < data->lists.size(); n++) {
        const t_drawlist* list = data->lists[n];
        for (const t_draw& command : list->draws) {
            const int here = at++;
            if (command.callback) {
                const bool reset = command.callback == reset_drawing;
                hidden = command.callback == celosia::platform::draw_effect && !shows[(size_t)(intptr_t)command.data];
                if (hidden || (reset && !changed))
                    continue;
                changed = !reset;
                steps.push_back({ .callback = &command, .list = list });
                continue;
            }
            if (hidden || command.count == 0 || !command.texture)
                continue;
            const t_rect clip(command.clip.min * data->scale, command.clip.max * data->scale);
            for (int r = 0; r < region.count; r++) {
                t_rect part = region.rects[r];
                part.clip(clip);
                if (here < from[r] || part.min.x >= part.max.x || part.min.y >= part.max.y)
                    continue;
                const int x = (int)part.min.x, y = (int)part.min.y, w = (int)part.max.x - x, h = (int)part.max.y - y;
                if (w > 0 && h > 0)
                    steps.push_back({ .texture = command.texture, .x = x, .y = y, .w = w, .h = h, .first = first_index + command.index, .count = command.count, .vertex = first_vertex + command.vertex });
            }
        }
        first_index += (unsigned int)list->indices.size();
        first_vertex += (unsigned int)list->vertices.size();
    }
}

void celosia::core::drawing::plan(const t_draw_data* data, const t_region& changed, const t_vec2& image) {
    const t_rect frame(t_vec2(0.f, 0.f), smaller(floored(data->size * data->scale + t_vec2(0.5f, 0.5f)), image));
    region = changed;
    region.clip(frame);
    find_glass(data, frame);
    std::fill(std::begin(before), std::end(before), INT_MAX);
    while (!plan_copies(data, frame)) {}
    changes::lost.assign(effects::commands.size(), { .whole = true });
    for (const t_glass& g : glass)
        changes::lost[g.effect] = g.lost;
    find_shown_effects(data);
    make_steps(data);

    to_clear.clear();
    for (int r = 0; r < region.count && !region.whole; r++)
        if (from[r] == 0)
            to_clear.rects[to_clear.count++] = region.rects[r];
    platform::frame_stats.drawn_pixels = (int)region.pixels();
}

int celosia::core::drawing::passes(const t_copy& copy, int width, int height, t_pass (&out)[4]) {
    if (copy.soften < 0)
        return 0;
    const int last = smaller(effects::commands[copy.soften].level, effects::backdrop_levels(width, height) - 1);
    for (int level = 1; level <= last; level++) {
        const t_region& parts = level == last ? copy.soft : copy.parts;
        const float size = (float)(1 << level);
        t_pass& pass = out[level - 1];
        pass = { level, level == last };
        for (int i = 0; i < parts.count; i++) {
            const t_rect& part = parts.rects[i];
            pass.parts.add(widened(t_rect(part.min / size, part.max / size), 0.f, t_rect(0.f, 0.f, (float)(width >> level), (float)(height >> level))), true);
        }
        if (pass.parts.empty()) // nothing but the last odd row or column of the frame
            return level - 1;
    }
    return last;
}
