#include "../ui.h"

// a frame is drawn as a whole or in parts. what's outside of them stays as it is, the window's image still has it from an earlier
// frame. glass is what makes that difficult: it shows what's under it, which is copied out of the frame into the backdrop before
// it's drawn. the backdrop keeps those copies, so as long as nothing changed behind it glass can be drawn again without another
// one. where something did, or the copy for other glass went over it, it's only that part that has to be copied and blurred again.
// the image has the finished glass there by now, so all that's under it is drawn again as well

using celosia::core::changes::t_region;
using celosia::core::drawing::t_sight;
using celosia::core::drawing::t_copy;
using celosia::core::drawing::region;
namespace effects = celosia::effects;

static ImRect drawn_area(const ImDrawData* data, const ImDrawList* list, const ImDrawCmd& command) { // what a draw covers, in framebuffer pixels
    ImRect area(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    const ImDrawVert* vertices = list->VtxBuffer.Data + command.VtxOffset;
    const ImDrawIdx* indices = list->IdxBuffer.Data + command.IdxOffset;
    for (unsigned int i = 0; i < command.ElemCount; i++)
        area.Add(vertices[indices[i]].pos);
    area.ClipWithFull(ImRect(command.ClipRect));
    return ImRect(area.Min * data->FramebufferScale, area.Max * data->FramebufferScale);
}

static bool is_rect(const ImDrawList* list, const ImDrawCmd& command) { // the draw is one, straight up
    if (command.ElemCount != 6)
        return false;
    const ImDrawVert* vertices = list->VtxBuffer.Data + command.VtxOffset;
    const ImDrawIdx* indices = list->IdxBuffer.Data + command.IdxOffset;
    const ImVec2 a = vertices[indices[0]].pos, b = vertices[indices[1]].pos, c = vertices[indices[2]].pos, d = vertices[indices[5]].pos;
    return indices[3] == indices[0] && indices[4] == indices[2] && b == ImVec2(c.x, a.y) && d == ImVec2(a.x, c.y);
}

static ImRect widened(ImRect rect, float by, const ImRect& to) { // to whole pixels, not past to
    rect.Expand(by);
    rect.ClipWith(to);
    return ImRect(floorf(rect.Min.x), floorf(rect.Min.y), ceilf(rect.Max.x), ceilf(rect.Max.y));
}

ImRect t_sight::looks_at(const ImRect& part) const {
    ImRect own = part;
    own.ClipWith(area);
    return widened(own, reach, needed);
}

ImRect t_sight::seen_from(const ImRect& part) const { return widened(part, reach, area); }

t_sight celosia::core::drawing::sight(const ImDrawData* data, const ImDrawList* list, int callback) {
    const effects::t_command& effect = effects::commands[(size_t)(intptr_t)list->CmdBuffer[callback].UserCallbackData];
    ImRect area(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    int draws = 0;
    bool straight = true;
    for (int k = callback + 1; k < list->CmdBuffer.Size && !list->CmdBuffer[k].UserCallback; k++) // up to the next callback, it's what the effect draws
        if (list->CmdBuffer[k].ElemCount > 0) {
            area.Add(drawn_area(data, list, list->CmdBuffer[k]));
            straight = straight && draws++ == 0 && is_rect(list, list->CmdBuffer[k]);
        }
    if (area.GetWidth() <= 0.f || area.GetHeight() <= 0.f)
        return {};

    t_sight out = { area };
    if (!(effect.shader->uses & effects::uses_backdrop))
        return out;
    const ImRect frame(ImVec2(0.f, 0.f), ImFloor(data->DisplaySize * data->FramebufferScale + ImVec2(0.5f, 0.5f)));
    out.needed = frame;
    if (effect.reach < FLT_MAX) {
        out.needed = area;
        out.needed.Expand(effect.reach + 2.f); // and what linear filtering touches
        out.needed.Min = ImFloor(out.needed.Min);
        out.needed.Max = ImFloor(out.needed.Max + ImVec2(1.f, 1.f));
        out.needed.ClipWithFull(frame);
    }
    out.reach = effect.level > 0 ? effect.reach + 2.f : FLT_MAX; // a shader of an app's own says how far it looks past its shape, not from where
    if (effect.level > 0) { // the shape and what sampling the level reaches past it
        const float margin = (float)(2 << effect.level);
        out.soft = ImRect(ImFloor(area.Min - ImVec2(margin, margin)), ImFloor(area.Max + ImVec2(margin, margin)));
        out.soft.ClipWithFull(frame);
        if (straight) // the built-in one, a shader of an app's own may leave out pixels
            out.covers = ImRect(ceilf(area.Min.x), ceilf(area.Min.y), floorf(area.Max.x), floorf(area.Max.y));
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
static ImVector<t_glass> glass;   // in the order it's drawn
static std::vector<char> shows;   // for each of effects::commands: some of it is in the region
static int from[t_region::most];  // for each part of the region: how many of the frame's commands come before the first that shows in it. what's under glass doesn't
static int before[t_region::most]; // and which of the commands that one has to be before, because something is copied there
static t_region stale; // see plan()

static bool is_drawn(const ImRect& area, int at) {
    for (int r = 0; r < region.count; r++)
        if (at >= from[r] && region.rects[r].Overlaps(area))
            return true;
    return false;
}

// a copy interrupts drawing. so glass shares one with the glass before it when nothing was drawn since where it looks, the picture
// stays exactly the same
static void find_glass(const ImDrawData* data, const ImRect& frame) {
    static ImVector<ImRect> drawn; // since the group's first
    drawn.resize(0);
    glass.resize(0);
    int group = -1, blur = -1, at = 0; // blur: the first one in the group
    for (int n = 0; n < data->CmdListsCount; n++) {
        const ImDrawList* list = data->CmdLists[n];
        for (int i = 0; i < list->CmdBuffer.Size; i++, at++) {
            const ImDrawCmd& command = list->CmdBuffer[i];
            if (!command.UserCallback) {
                if (group >= 0 && command.ElemCount > 0)
                    drawn.push_back(drawn_area(data, list, command));
                continue;
            }
            const int index = (int)(intptr_t)command.UserCallbackData;
            if (command.UserCallback != celosia::platform::draw_effect || !(effects::commands[index].shader->uses & effects::uses_backdrop))
                continue;
            t_sight sight = celosia::core::drawing::sight(data, list, i);
            sight.needed.ClipWithFull(frame);
            sight.soft.ClipWithFull(frame);
            if (sight.needed.GetWidth() <= 0.f || sight.needed.GetHeight() <= 0.f)
                continue;
            const effects::t_command& effect = effects::commands[index];
            bool share = group >= 0 && (effect.level == 0 || blur < 0 || same_blur(effects::commands[blur], effect));
            for (int k = 0; share && k < drawn.Size; k++)
                share = !drawn[k].Overlaps(sight.needed);
            if (!share) {
                group++;
                blur = -1;
                drawn.resize(0);
            }
            if (effect.level > 0 && blur < 0)
                blur = index;
            glass.push_back({ index, at, group, sight });
        }
    }
}

// what the frame's commands draw in there from that one on, a rectangle around all of it
static ImRect drawn_since(const ImDrawData* data, int since, const ImRect& there) {
    ImRect out(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    const ImRect units(there.Min / data->FramebufferScale, there.Max / data->FramebufferScale);
    int at = 0;
    for (int n = 0; n < data->CmdListsCount; at += data->CmdLists[n++]->CmdBuffer.Size) {
        const ImDrawList* list = data->CmdLists[n];
        for (int i = ImMax(since - at, 0); i < list->CmdBuffer.Size; i++) {
            const ImDrawCmd& command = list->CmdBuffer[i];
            ImRect clip = units;
            clip.ClipWith(ImRect(command.ClipRect));
            if (command.UserCallback || clip.Min.x >= clip.Max.x || clip.Min.y >= clip.Max.y)
                continue;
            const ImDrawVert* vertices = list->VtxBuffer.Data + command.VtxOffset;
            const ImDrawIdx* index = list->IdxBuffer.Data + command.IdxOffset;
            for (const ImDrawIdx* const end = index + command.ElemCount; index < end; index += 3) {
                const ImVec2 a = vertices[index[0]].pos, b = vertices[index[1]].pos, c = vertices[index[2]].pos;
                const ImRect triangle(ImMin(ImMin(a, b), c), ImMax(ImMax(a, b), c));
                if (triangle.Overlaps(clip)) {
                    ImRect part = triangle;
                    part.ClipWith(clip);
                    out.Add(part);
                }
            }
        }
    }
    return out.Min.x < out.Max.x && out.Min.y < out.Max.y ? widened(ImRect(out.Min * data->FramebufferScale, out.Max * data->FramebufferScale), 0.f, there) : ImRect();
}

// the copy for the glass from begin to end, when any of it is drawn that needs it. it's taken from the window's image, that has it
// from the frame before where nothing is drawn after it. everywhere else what's under the glass has to be drawn again: false when
// that's more than there was to draw
static bool plan_copy(const ImDrawData* data, int begin, int end) {
    t_copy copy;
    int first = -1; // it's made before that one, nothing that any of them looks at was drawn since the first
    for (int k = begin; k < end; k++) {
        const t_glass& g = glass[k];
        if (!g.drawn)
            continue;
        if (first < 0)
            first = k;
        for (int r = 0; r < region.count; r++) {
            if (g.at < from[r] || !region.rects[r].Overlaps(g.sight.area))
                continue;
            const ImRect looks_at = g.sight.looks_at(region.rects[r]);
            for (int l = 0; l < g.lost.count; l++) {
                ImRect part = g.lost.rects[l];
                if (!part.Overlaps(looks_at))
                    continue;
                part.ClipWith(looks_at);
                copy.parts.add(part.Overlaps(g.sight.area) ? g.lost.rects[l] : part, true); // in the glass it's drawn again too because of that, and looks further. it ends with all of it
            }
        }
    }
    if (copy.parts.empty())
        return true;

    t_region again;
    for (int i = 0; i < copy.parts.count; i++) {
        const ImRect& part = copy.parts.rects[i];
        if (region.contains(part))
            continue;
        again.add(stale.whole ? part : drawn_since(data, glass[first].at, part), true);
        for (int k = 0; k < stale.count; k++)
            if (part.Overlaps(stale.rects[k]))
                again.add(widened(part, 0.f, stale.rects[k]), true);
    }
    bool settled = true;
    for (int i = 0; i < again.count; i++)
        if (!region.contains(again.rects[i])) {
            region.add(again.rects[i]);
            std::fill(std::begin(before), std::end(before), INT_MAX); // they're other parts now
            settled = false;
        }
    for (int r = 0; r < region.count && settled; r++)
        if (from[r] >= glass[first].at && copy.parts.overlaps(region.rects[r])) {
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
    for (int k = 0; k < glass.Size; k++)
        for (int i = 0; i < written.count && (k < begin || k >= end); i++)
            glass[k].lost.add(widened(written.rects[i], size, glass[k].sight.needed), true);
    effects::commands[glass[first].effect].copy = (int)celosia::core::drawing::copies.size();
    celosia::core::drawing::copies.push_back(copy);
    return true;
}

static bool plan_copies(const ImDrawData* data, const ImRect& frame) { // for all of the glass in the region. false when it has to begin again with more in it
    if (region.whole || region.pixels() > frame.GetArea() * celosia::core::changes::nearly_all) {
        region.whole = true;
        region.count = 1;
        region.rects[0] = frame;
    }
    for (int r = 0; r < region.count; r++) {
        from[r] = 0;
        for (const t_glass& g : glass)
            if (!region.whole && g.at < before[r] && g.sight.covers.Contains(region.rects[r]))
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
    for (int begin = 0, end = 0; begin < glass.Size; begin = end) {
        while (end < glass.Size && glass[end].group == glass[begin].group)
            end++;
        if (!plan_copy(data, begin, end))
            return false;
    }
    return true;
}

static void find_shown_effects(const ImDrawData* data) {
    shows.assign(effects::commands.size(), 0);
    for (const t_glass& g : glass)
        shows[g.effect] = g.drawn;
    int at = 0;
    for (int n = 0; n < data->CmdListsCount; n++) {
        const ImDrawList* list = data->CmdLists[n];
        for (int i = 0; i < list->CmdBuffer.Size; i++, at++)
            if (list->CmdBuffer[i].UserCallback == celosia::platform::draw_effect)
                if (const int index = (int)(intptr_t)list->CmdBuffer[i].UserCallbackData; !(effects::commands[index].shader->uses & effects::uses_backdrop))
                    shows[index] = is_drawn(celosia::core::drawing::sight(data, list, i).area, at);
    }
}

static void make_steps(const ImDrawData* data) {
    using celosia::core::drawing::steps;
    steps.clear();
    int at = 0;
    unsigned int first_index = 0, first_vertex = 0; // the list's
    bool hidden = false; // the effect doesn't show, what it draws is left out along with it
    bool changed = false; // a callback did something, ImDrawCallback_ResetRenderState has to undo it
    for (int n = 0; n < data->CmdListsCount; n++) {
        const ImDrawList* list = data->CmdLists[n];
        for (const ImDrawCmd& command : list->CmdBuffer) {
            const int here = at++;
            if (command.UserCallback) {
                const bool reset = command.UserCallback == ImDrawCallback_ResetRenderState;
                hidden = command.UserCallback == celosia::platform::draw_effect && !shows[(size_t)(intptr_t)command.UserCallbackData];
                if (hidden || (reset && !changed))
                    continue;
                changed = !reset;
                steps.push_back({ .callback = &command, .list = list });
                continue;
            }
            if (hidden || command.ElemCount == 0 || !command.TextureId)
                continue;
            const ImRect clip(ImVec2(command.ClipRect.x, command.ClipRect.y) * data->FramebufferScale, ImVec2(command.ClipRect.z, command.ClipRect.w) * data->FramebufferScale);
            for (int r = 0; r < region.count; r++) {
                ImRect part = region.rects[r];
                part.ClipWith(clip);
                const int x = (int)part.Min.x, y = (int)part.Min.y, w = (int)part.Max.x - x, h = (int)part.Max.y - y;
                if (here >= from[r] && w > 0 && h > 0)
                    steps.push_back({ .texture = command.TextureId, .x = x, .y = y, .w = w, .h = h, .first = first_index + command.IdxOffset, .count = command.ElemCount, .vertex = first_vertex + command.VtxOffset });
            }
        }
        first_index += (unsigned int)list->IdxBuffer.Size;
        first_vertex += (unsigned int)list->VtxBuffer.Size;
    }
}

void celosia::core::drawing::plan(const ImDrawData* data, const t_region& changed, const ImVec2& image, const t_region& older) {
    const ImRect frame(ImVec2(0.f, 0.f), ImMin(ImFloor(data->DisplaySize * data->FramebufferScale + ImVec2(0.5f, 0.5f)), image));
    region = changed;
    region.clip(frame);
    stale = older;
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
    const int last = ImMin(effects::commands[copy.soften].level, effects::backdrop_levels(width, height) - 1);
    for (int level = 1; level <= last; level++) {
        const t_region& parts = level == last ? copy.soft : copy.parts;
        const float size = (float)(1 << level);
        t_pass& pass = out[level - 1];
        pass = { level, level == last };
        for (int i = 0; i < parts.count; i++) {
            const ImRect& part = parts.rects[i];
            pass.parts.add(widened(ImRect(part.Min / size, part.Max / size), 0.f, ImRect(0.f, 0.f, (float)(width >> level), (float)(height >> level))), true);
        }
        if (pass.parts.empty()) // nothing but the last odd row or column of the frame
            return level - 1;
    }
    return last;
}
