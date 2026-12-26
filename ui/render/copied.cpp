#include "../ui.h"
#include "copied.h"
#include <algorithm>

using celosia::render::t_copy;

static bool is_batched(const celosia::t_vertex& vertex) { return vertex.uv.x > celosia::effects::batched_uv - 0.5f; }
static int batched_at(const celosia::t_vertex& vertex) { return (int)(vertex.uv.x - celosia::effects::batched_uv + 0.5f); }

static uint64_t version_of(celosia::t_texture texture) { // the fonts' changes with each new letter, that doesn't matter to those that are there
    return texture == celosia::resources::fonts::atlas.texture ? 0 : celosia::platform::texture_version(texture);
}

static float fills(const celosia::t_vertex& vertex, bool from_fonts, const std::vector<celosia::effects::t_batched>& batch) { // how much something with that corner covers what's under it, 0 for a line or a letter
    using namespace celosia;
    const float alpha = (float)(vertex.color >> 24) / 255.f;
    if (is_batched(vertex)) // of those only a gradient
        return vertex.uv.y < 0.5f ? alpha * batch[batched_at(vertex)].color_a.w : 0.f;
    if (!from_fonts || vertex.uv.x == plain_uv)
        return alpha;
    if (vertex.uv.x < 0.f)
        return floorf(vertex.uv.y / round_step + 0.5f) < 2.f ? alpha : 0.f; // not an outline
    const t_vec2 white = resources::fonts::atlas.white;
    return vertex.uv.x == white.x && vertex.uv.y == white.y ? alpha : 0.f;
}

void t_copy::clear() {
    parts.clear();
    vertices.clear();
    indices.clear();
    effects.clear();
    constants.clear();
    batch.clear();
    covered = 0.f;
}

struct t_copy::t_taking {
    t_rect rect; // of the widget, in the ui
    float filled = 0.f, covers = 0.f; // of its area
};

static t_rect flipped(const t_rect& r, float about) { return t_rect(about - r.max.x, r.min.y, about - r.min.x, r.max.y); }

// in a core::from_left things are the wrong way round up to its end, but for clip rects and the scroll areas that are done
void t_copy::add(t_taking& now, const core::t_surface* surface, int first_vertex, int first_index, bool within) { // within: it's one of those
    const t_drawlist& from = surface->drawlist;
    const t_draw_frame& frame = t_drawlist::frame;
    const t_vec2 pixels = ui::framebuffer_scale;
    const bool turned = frame.turned && !within;
    const t_rect edge = surface->from_left ? flipped(surface->clip, surface->about) : surface->clip;
    const auto from_there = [&](t_rect r) { // of an effect, in pixels
        if (frame.turned)
            r = flipped(r, frame.turned_about * pixels.x);
        return t_rect(r.min - now.rect.min * pixels, r.max - now.rect.min * pixels);
    };
    const auto open = [&](t_rect clip) { // where only the surface's edge cuts it off it's whole again
        constexpr float far_away = 100000.f;
        if (!within) {
            if (clip.min.x <= edge.min.x) clip.min.x -= far_away;
            if (clip.min.y <= edge.min.y) clip.min.y -= far_away;
            if (clip.max.x >= edge.max.x) clip.max.x += far_away;
            if (clip.max.y >= edge.max.y) clip.max.y += far_away;
        }
        return t_rect(clip.min - now.rect.min, clip.max - now.rect.min);
    };

    int effect = -1; // what draws are drawn by, one of ours
    const t_draw* by = nullptr;
    for (const t_draw& draw : from.draws) {
        if (draw.callback) {
            by = draw.callback != reset_drawing ? &draw : nullptr;
            effect = -1;
            continue;
        }
        if (draw.count == 0 || (int)(draw.index + draw.count) <= first_index)
            continue;
        if (by && effect < 0) {
            const auto which = (size_t)(intptr_t)by->data;
            if (by->callback != platform::draw_effect || which >= celosia::effects::commands.size())
                continue;
            t_effect one = { celosia::effects::commands[which] };
            if (one.command.shader->uses & celosia::effects::uses_backdrop) // there's something else under it
                continue;
            for (int i = 0; i < celosia::effects::max_textures; i++)
                one.versions[i] = version_of(one.command.textures[i]);
            const float* const values = &celosia::effects::constants[one.command.first];
            const t_rect place = from_there(t_rect(values[0], values[1], values[2], values[3])); // they all begin with that
            one.command.first = (int)constants.size();
            constants.insert(constants.end(), values, values + one.command.floats);
            memcpy(&constants[one.command.first], &place, sizeof(place));
            effect = (int)effects.size();
            effects.push_back(one);
        }

        const int begin = larger((int)draw.index, first_index), end = (int)(draw.index + draw.count);
        int lowest = INT_MAX, highest = -1;
        for (int i = begin; i < end; i++) {
            lowest = smaller(lowest, (int)from.indices[i]);
            highest = larger(highest, (int)from.indices[i]);
        }
        if ((int)draw.vertex + lowest < first_vertex) // that's something else's
            continue;
        const bool from_fonts = draw.texture == resources::fonts::atlas.texture;
        const int first = (int)vertices.size();
        int last = -1; // which one of the batch
        for (int i = lowest; i <= highest; i++) {
            t_vertex vertex = from.vertices[draw.vertex + i];
            vertex.pos = t_vec2(turned ? frame.turned_about - vertex.pos.x : vertex.pos.x, vertex.pos.y) - now.rect.min;
            if (is_batched(vertex)) { // four in a row are one's
                const int at = batched_at(vertex);
                if (last != at) {
                    last = at;
                    batch.push_back(celosia::effects::batch[at]);
                    t_vec4& r = batch.back().rect;
                    const t_rect place = from_there(t_rect(r.x, r.y, r.z, r.w));
                    r = t_vec4(place.min.x, place.min.y, place.max.x, place.max.y);
                }
                vertex.uv.x = celosia::effects::batched_uv + (float)(batch.size() - 1);
            }
            vertices.push_back(vertex);
        }
        for (int i = begin; i < end; i++)
            indices.push_back((t_index)(from.indices[i] - lowest));
        for (size_t i = indices.size() - (end - begin); i + 2 < indices.size(); i += 3) {
            const t_vertex &a = vertices[first + indices[i]], &b = vertices[first + indices[i + 1]], &c = vertices[first + indices[i + 2]];
            const t_vec2 ab = b.pos - a.pos, ac = c.pos - a.pos;
            if (const float alpha = effect >= 0 ? 1.f : fills(a, from_fonts, batch); alpha > 0.f) {
                const float area = fabsf(ab.x * ac.y - ab.y * ac.x) * 0.5f;
                now.filled += area;
                now.covers += area * alpha;
            }
        }
        parts.push_back({ open(draw.clip), draw.texture, version_of(draw.texture), effect, highest - lowest + 1, end - begin });
    }
    if (within)
        for (const core::t_surface* const child : surface->children)
            add(now, child, 0, 0, true);
}

bool t_copy::take(const core::t_last& widget) {
    const core::t_surface* const surface = widget.surface;
    const auto& draws = surface->drawlist.draws;
    if (std::none_of(draws.begin(), draws.end(), [&](const t_draw& draw) { return !draw.callback && draw.count > 0 && (int)(draw.index + draw.count) > widget.indices; }))
        return false;
    clear();
    const t_draw_frame& frame = t_drawlist::frame;
    t_taking now = { .rect = frame.turned ? flipped(widget.rect, frame.turned_about) : widget.rect };
    add(now, surface, widget.vertices, widget.indices, false);
    for (size_t i = widget.areas; i < surface->children.size(); i++) // they're over it
        add(now, surface->children[i], 0, 0, true);
    letters = resources::fonts::atlas.version;
    place = t_rect(t_vec2(0.f, 0.f), now.rect.size());
    covered = now.filled >= place.max.x * place.max.y * 0.75f ? now.covers / now.filled : 0.f;
    if (covered == 0.f && !vertices.empty()) { // a text in a row that's as wide as the list
        float left = place.max.x, right = 0.f;
        for (const t_vertex& vertex : vertices) {
            left = smaller(left, vertex.pos.x);
            right = larger(right, vertex.pos.x);
        }
        place.min.x = clamp(floorf(left), 0.f, larger(place.max.x - 1.f, 0.f));
        place.max.x = clamp(ceilf(right), place.min.x + 1.f, place.max.x);
    }
    return true;
}

void t_copy::draw(t_drawlist* drawlist, t_vec2 pos, float alpha) const {
    const t_vec2 pixels = ui::framebuffer_scale;
    pos -= place.min;
    const auto there = [](t_texture texture, uint64_t version) { return !texture || version_of(texture) == version; };
    static std::vector<int> again; // where in the frame's batch ours are
    again.assign(batch.size(), -2);
    int vertex = 0, index = 0;
    for (const t_part& part : parts) {
        const int from = std::exchange(vertex, vertex + part.vertices), first = std::exchange(index, index + part.indices);
        const t_effect* const effect = part.effect >= 0 ? &effects[part.effect] : nullptr;
        // the texture of the fonts is another one, or has them elsewhere
        if (part.version == 0 && part.texture && (part.texture != resources::fonts::atlas.texture || letters != resources::fonts::atlas.version))
            continue;
        if (!there(part.texture, part.version) || (effect && !std::equal(std::begin(effect->versions), std::end(effect->versions), std::begin(effect->command.textures), [&](uint64_t version, t_texture texture) { return there(texture, version); })))
            continue;
        drawlist->push_clip(part.clip.min + pos, part.clip.max + pos, true);
        drawlist->push_texture(part.texture);
        if (effect)
            celosia::effects::begin_again(drawlist, effect->command, &constants[effect->command.first], pos * pixels);
        const t_drawlist::t_room room = drawlist->reserve(part.indices, part.vertices);
        for (int i = 0; i < part.vertices; i++) {
            t_vertex& v = room.vertices[i] = vertices[from + i];
            v.pos += pos;
            float shows = alpha;
            if (is_batched(v)) {
                int& at = again[batched_at(v)];
                if (at == -2)
                    at = celosia::effects::batch_again(drawlist, (int)(room.vertices - drawlist->vertices.data()) + i, batch[batched_at(v)], pos * pixels);
                if (at < 0)
                    shows = 0.f;
                v.uv.x = celosia::effects::batched_uv + (float)larger(at, 0);
            }
            v.color = render::faded(v.color, shows);
        }
        for (int i = 0; i < part.indices; i++)
            room.indices[i] = (t_index)(room.first + indices[first + i]);
        if (effect)
            celosia::effects::end_again(drawlist);
        drawlist->pop_texture();
        drawlist->pop_clip();
    }
}
