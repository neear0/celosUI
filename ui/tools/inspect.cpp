#include "inspect.h"
#include "../resources/loading.h"
#include <algorithm>
#include <chrono>

// a widget doesn't say which values of the theme it uses, and an app's own don't either. so it's tried out: the app's frame is
// built again with one value changed, and when the thing that's looked at isn't drawn the same it uses that one. there are
// hundreds of values, so many of them are changed at once, and one half after the other when that makes a difference. nobody
// sees any of these frames, and the app's go on in between

using namespace celosia;
namespace themes = style::themes;

namespace {
    struct t_drawn { // what something is made of in one frame. where it is doesn't count
        bool there = false;
        std::vector<t_vertex> vertices;
        std::vector<t_vec4> rects;     // of its effects
        std::vector<float> numbers;    // and what else those are given
        std::vector<const void*> uses; // shaders and textures

        bool same(const t_drawn& other) const;
        bool empty() const { return vertices.empty() && uses.empty() && rects.empty(); }
    };

    struct t_place { // in what's being drawn
        const t_drawlist* list = nullptr;
        int vertex = -1, command = -1, batched = -1;
    };

    struct t_inspection {
        tools::t_inspected found;
        std::vector<std::vector<int>> left; // to try, all in one of them at once
        t_id drawn_by = 0;                  // what's looked at: the thing itself, or what it's in when that draws it
        t_id id = 0;                        // the one it came with, and which one with that it is
        int nth = 0;

        // of the frame that's built
        std::vector<std::pair<t_place, t_place>> parts; // what's drawn from the one to the other is it
        t_place began;                      // the popup that was last
        const t_drawlist* whole = nullptr;  // one that's all of it
        const core::t_surface* on = nullptr; // the window or popup it's in
        int index = -1, newest = -1;        // its place in the tree, and the last one's
        int same_id = 0;                    // so many came with its id
        bool in_one = false;                // its parts belong together, how far they are from each other counts
        bool filled = false;                // it only holds others: what's in it is looked at
        size_t outside = 0;                 // how much of the call stack is outside of the app's frame

        bool shaded[std::size(themes::all_fills)] = {}; // the kinds of widgets that have a shader, the theme's or the app's
        int waited = 0;                     // frames, until nothing moved
        bool begun = false;
        int restless = 0;                   // how often it was different without anything being changed
        std::vector<void*> stack;
        std::unique_ptr<t_loading<std::vector<tools::t_code_place>>> places;
    };
}
static t_inspection current;
static const ui::t_kept kept(current);

static double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

bool t_drawn::same(const t_drawn& other) const {
    const auto close = [](float a, float b) { return fabsf(a - b) < 1.1f; }; // somewhere else a line can be rounded to the next pixel, what's tried makes more of a difference
    const auto equal = [](const auto& a, const auto& b, const auto& f) { return std::equal(a.begin(), a.end(), b.begin(), b.end(), f); };
    return there == other.there && uses == other.uses &&
        equal(vertices, other.vertices, [&](const t_vertex& a, const t_vertex& b) { return a.color == b.color && close(a.pos.x, b.pos.x) && close(a.pos.y, b.pos.y) && a.uv.x == b.uv.x && a.uv.y == b.uv.y; }) &&
        equal(rects, other.rects, [&](const t_vec4& a, const t_vec4& b) { return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z) && close(a.w, b.w); }) &&
        equal(numbers, other.numbers, [](float a, float b) { return fabsf(a - b) <= 0.0001f * larger(1.f, fabsf(a)); });
}

static bool is_it(int index, t_id id) {
    t_inspection& it = current;
    if (index <= it.newest) // it came before
        return index == it.index;
    it.newest = index;
    for (int n = 0; n < 10 && !it.id; n++)
        if ((n == 0 ? id : accessibility::repeated_id(id, n)) == it.drawn_by)
            it.id = id, it.nth = n;
    if (!it.id || id != it.id || it.same_id++ != it.nth)
        return false;
    it.index = index;
    return true;
}

static bool in_it(int index, const accessibility::t_node& node) { // what it's in comes before it in the tree
    const accessibility::t_node* const nodes = &node - index;
    int in = node.parent;
    while (in > current.index)
        in = nodes[in].parent;
    return current.index >= 0 && in == current.index;
}

static void comes(int index, const accessibility::t_node& node) { // accessibility::watcher
    t_inspection& it = current;
    core::t_surface* const surface = core::surface();
    if (!core::trial || !surface)
        return;
    const core::t_surface* on = surface;
    while (on->parent)
        on = on->parent;
    t_drawlist* const list = &surface->drawlist;
    const t_place now = { list, list->vertices.size(), (int)effects::commands.size(), (int)effects::batch.size() };
    if (surface->kind == core::t_surface::popup && now.vertex == 0 && it.began.list != list)
        it.began = now;
    for (auto& [from, to] : it.parts) { // whatever comes next ends what was drawn before, in each list on its own
        if (to.command < 0)
            to.command = now.command, to.batched = now.batched;
        if (now.list == from.list && to.vertex < 0)
            to.vertex = now.vertex;
    }

    const bool it_is = is_it(index, node.id);
    if (it_is && !it.on) {
        it.on = on;
        it.in_one = !it.filled && (node.is_item || accessibility::is_picked_from(node.role));
        if (it.stack.empty() && it.drawn_by == it.found.node && index > 0) {
            it.stack = tools::call_stack();
            it.stack.resize(it.stack.size() - smaller(it.outside, it.stack.size()));
        }
    }
    // a popup that's all of it is drawn before it says what it is, and its border after it's gone
    t_place from = now;
    if (t_rect rect = node.rect; it_is && !it.whole && it.began.list == list && rect.width() > 0.f) {
        rect.expand(1.f);
        if (rect.contains(core::in_window(surface->rect())))
            it.whole = list, from = it.began;
    }
    // what's drawn in a popup before it says what it is isn't of what opened it
    if (!(it_is && it.on == on) && !(it.whole == list && index < it.index) && !(it.filled && in_it(index, node)))
        return;
    it.parts.push_back({ from, {} });
    // there's a lot more room, it may be out of view only because of what's being tried
    static const t_vec2 further(10000.f, 10000.f);
    const t_rect clip = list->clip();
    list->pop_clip();
    list->push_clip(clip.min - further, clip.max + further);
}

static t_drawn read_parts() { // of the frame that's just built
    const t_inspection& it = current;
    t_drawn out;
    out.there = it.index >= 0;
    t_vec2 first(FLT_MAX, FLT_MAX);
    const auto relative_to = [&](t_vec2 pos) {
        if (first.x == FLT_MAX)
            first = pos;
    };
    for (const auto& [from, to] : it.parts) {
        const auto& all = from.list->vertices;
        const int end = to.vertex < 0 ? all.size() : to.vertex, last = to.command < 0 ? (int)effects::commands.size() : to.command, last_batched = to.command < 0 ? (int)effects::batch.size() : to.batched;
        if (!it.in_one)
            first = t_vec2(FLT_MAX, FLT_MAX);
        for (int i = from.command; i < last; i++) {
            const effects::t_command& command = effects::commands[i];
            const float* const given = &effects::constants[command.first];
            out.uses.push_back(command.shader);
            out.uses.insert(out.uses.end(), std::begin(command.textures), std::end(command.textures));
            const auto numbers = [&](const float* values, size_t count) { out.numbers.insert(out.numbers.end(), values, values + count); };
            const t_vec4 rect = *(const t_vec4*)given; // all of them begin with it, in pixels
            const float pixel = effects::to_pixels(1.f);
            relative_to(t_vec2(rect.x, rect.y) / pixel);
            out.rects.push_back(t_vec4(rect.x - first.x * pixel, rect.y - first.y * pixel, rect.z - first.x * pixel, rect.w - first.y * pixel));
            if (command.shader->make) { // where the mouse is and what time it is come from elsewhere
                const auto* const in = (const effects::t_inputs*)given;
                numbers(&in->rounding, 4);
                numbers(given + sizeof(*in) / sizeof(float), command.floats - sizeof(*in) / sizeof(float));
            }
            else
                numbers(given + 4, command.floats - 4);
        }
        for (int i = from.batched; i < last_batched; i++) {
            const effects::t_batched& one = effects::batch[i];
            const float pixel = effects::to_pixels(1.f);
            relative_to(t_vec2(one.rect.x, one.rect.y) / pixel);
            out.rects.push_back(t_vec4(one.rect.x - first.x * pixel, one.rect.y - first.y * pixel, one.rect.z - first.x * pixel, one.rect.w - first.y * pixel));
            out.numbers.insert(out.numbers.end(), &one.color_a.x, &one.color_a.x + 12);
        }
        for (int i = from.vertex; i < end; i++) {
            t_vertex vertex = all[i];
            relative_to(vertex.pos);
            vertex.pos -= first;
            if (vertex.uv.x >= effects::batched_uv)
                vertex.uv.x -= (float)from.batched;
            out.vertices.push_back(vertex);
        }
    }
    return out;
}

static t_drawn drawn(void (*window)()) { // it, in another frame
    t_inspection& it = current;
    it.parts.clear();
    it.began = {};
    it.whole = nullptr;
    it.on = nullptr;
    it.index = it.newest = -1;
    it.same_id = 0;
    t_drawn out;
    core::try_out(window, [&out] { out = read_parts(); });
    return out;
}

static std::string another(const themes::t_theme& theme, const themes::t_value& value, bool less = false) { // than the one it has
    const std::string now = themes::value(theme, value.name);
    const auto numbers = [&](const auto& other) {
        std::string out;
        for (std::string_view left = now; !left.empty();) {
            const std::string word(left.substr(0, left.find(' ')));
            left.remove_prefix(smaller(word.size() + 1, left.size()));
            char* end;
            const float number = strtof(word.c_str(), &end);
            out += (out.empty() ? "" : " ") + (end != word.c_str() && !*end ? tools::number(other(number), 3) : word);
        }
        return out;
    };
    switch (value.kind) {
        case themes::value_color: case themes::value_tone: return now == "#FF00FF" ? "#00FF00" : "#FF00FF";
        case themes::value_font: {
            const float more = less ? -2.f : 2.f;
            return now.find(' ') != now.npos ? numbers([more](float size) { return size + more; }) : now + " " + tools::number(resources::fonts::size_of(resources::fonts::get(now)) + more, 2);
        }
        case themes::value_text: return now == "+" ? "x" : "+";
        case themes::value_shader: {
            for (int i = 0; i < count(themes::all_fills); i++)
                if (value.name == themes::all_fills[i].name && current.shaded[i])
                    return "none";
            const auto& all = effects::all();
            const auto any = std::find_if(all.begin(), all.end(), [](const effects::t_shader* shader) { // one without a picture may have nothing to show
                return shader->make && std::none_of(shader->parameters.begin(), shader->parameters.end(), [](const effects::t_parameter& parameter) { return parameter.type == effects::parameter_image; });
            });
            return any != all.end() ? (*any)->name : now;
        }
        default: // what goes up to 1 may be there already
            const bool share = value.name.starts_with("effects.") || value.name == "disabled" || value.name == "glass_floor";
            return numbers([share, less](float number) { return share ? (number > 0.5f ? number * 0.5f : number + 0.5f) : less ? number * 0.6f : number * 1.5f + 4.f; });
    }
}

static void end() {
    core::trials = nullptr;
    accessibility::watcher = nullptr;
}

static void find_values(void (*window)()) { // core::trials
    t_inspection& it = current;
    it.found.tried = true;
    // what comes in goes first, and what moves gets to where it goes
    if (input::pending() || input::used() || core::active() || (!it.begun && !ui::idle() && it.waited++ < 20)) {
        windows::happened();
        return;
    }
    it.begun = true;
    it.outside = tools::call_stack().size() - 1; // all but this function, which goes on from somewhere else
    const double until = seconds() + 0.008; // of one real frame
    const std::vector<themes::t_value>& values = themes::values();
    for (int i = 0; i < count(themes::all_fills); i++)
        it.shaded[i] = (bool)*themes::all_fills[i].used;
    themes::try_out([&] {
        const themes::t_theme theme = themes::chosen();
        const auto with = [&window, &theme, main = style::general::main_color](const themes::t_theme& other) {
            style::general::main_color = main; // a theme without an accent leaves the last one
            themes::set(other, true);
            return drawn(window);
        };
        t_drawn usual = with(theme);
        if (it.drawn_by == it.found.node)
            it.found.there = usual.there;
        const auto look_at = [&](const accessibility::t_node& other) {
            it.drawn_by = other.id;
            it.id = 0;
            usual = with(theme);
        };
        const accessibility::t_tree& tree = accessibility::tree();
        if (const accessibility::t_node* node = tree.find(it.drawn_by); node && usual.there && usual.empty() && !it.filled) {
            it.filled = node->first >= 0; // it only holds others
            if (it.filled)
                usual = with(theme);
            if (usual.empty()) { // it's in the text before it, or what it's in draws it
                it.filled = false;
                while (usual.empty() && node->parent >= 0) {
                    const accessibility::t_node* under = node->previous < 0 ? nullptr : &tree.nodes[node->previous];
                    while (under && !under->rect.contains(node->rect))
                        under = under->previous < 0 ? nullptr : &tree.nodes[under->previous];
                    node = under ? under : &tree.nodes[node->parent];
                    look_at(*node);
                }
            }
        }
        if (usual.empty())
            it.left.clear();
        for (const void* const shader : it.found.shaders.empty() ? usual.uses : std::vector<const void*>())
            if (const auto& all = effects::all(); std::find(all.begin(), all.end(), shader) != all.end())
                if (const auto* const of_app = (const effects::t_shader*)shader; of_app->make && std::find(it.found.shaders.begin(), it.found.shaders.end(), of_app->name) == it.found.shaders.end())
                    it.found.shaders.push_back(of_app->name);
        while (!it.left.empty()) {
            const std::vector<int> now = std::move(it.left.back());
            it.left.pop_back();
            themes::t_theme changed = theme;
            for (const int i : now)
                themes::set_value(changed, values[i].name, another(theme, values[i]));
            t_drawn other = with(changed);
            const auto gone = [&] { return !other.there || other.empty(); };
            if (now.size() == 1 && gone()) { // a list has room for fewer rows when each is taller, that says nothing about this one
                themes::set_value(changed, values[now[0]].name, another(theme, values[now[0]], true));
                other = with(changed);
                if (gone())
                    continue;
            }
            if (other.same(usual))
                continue;
            if (now.size() > 1) {
                const auto half = now.begin() + now.size() / 2;
                it.left.push_back({ half, now.end() });
                it.left.push_back({ now.begin(), half });
            }
            else if (t_drawn again = with(theme); again.same(usual))
                it.found.values.push_back(now[0]);
            else { // it's something else by itself
                usual = std::move(again);
                if (it.restless++ < 100)
                    it.left.push_back(now);
            }
            if (seconds() > until)
                break;
        }
    });
    core::try_out(window); // what an app keeps of a frame itself, like where something is, is of a usual one again
    if (it.left.empty()) {
        it.found.drawn_by = it.drawn_by;
        it.found.filled = it.filled;
        it.found.looked = true;
        end();
    }
    windows::happened();
}

void celosia::tools::inspect(t_id node) {
    if (current.places)
        current.places->stop();
    current = {};
    current.found.node = current.drawn_by = node;
    if (!node) {
        end();
        return;
    }
    std::vector<int>& all = current.left.emplace_back(themes::values().size());
    for (int i = 0; i < (int)all.size(); i++)
        all[i] = i;
    accessibility::watcher = comes;
    core::trials = find_values;
    windows::happened();
}

const tools::t_inspected& celosia::tools::inspected() {
    t_inspection& it = current;
    if (!it.stack.empty() && !it.places)
        it.places = std::make_unique<t_loading<std::vector<t_code_place>>>([stack = it.stack] { return places_in_app(stack); });
    if (it.found.looked && it.stack.empty()) // the window itself, or it's gone
        it.found.placed = true;
    if (it.places && !it.found.placed && (it.places->ready() || ui::fixed_step > 0.f)) { // a test's time doesn't go on meanwhile, so that waits for it
        it.found.code = it.places->get();
        it.found.placed = true;
    }
    return it.found;
}
