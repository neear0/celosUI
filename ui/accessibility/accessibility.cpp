#include "../ui.h"
#include <algorithm>

// the settings, and the description of a frame: a tree of what's on it, made anew every frame while something reads it.
// there are two, the one readers see and the one being made, they change places at the end of the frame

using namespace celosia::accessibility;

static std::atomic<bool> wanted = false;
static std::shared_ptr<t_description> own; // of the ui that's worked with, null until something wants it
static std::vector<int> parents;    // what's being filled, the last one is where the next goes
static int last_node = -1;
static t_action action;             // this frame's
static int waited = 0;              // frames, for what's pressed to scroll into view
static const ImGuiID root_id = 1;

const t_node* t_tree::find(ImGuiID id) const {
    const auto at = std::lower_bound(ids.begin(), ids.end(), std::pair(id, 0));
    return at != ids.end() && at->first == id ? &nodes[at->second] : nullptr;
}

const t_node* t_tree::focused() const {
    for (int i = 0; i < count; i++)
        if (nodes[i].state & state_focused)
            return &nodes[i];
    return nullptr;
}

std::shared_ptr<t_description> celosia::accessibility::description() {
    if (!own)
        own = std::make_shared<t_description>();
    return own;
}

const t_tree& celosia::accessibility::tree() { return description()->tree(); }

void celosia::accessibility::listen(bool always) {
    if (wanted.exchange(always) != always)
        ui::wake();
}

void celosia::accessibility::t_description::perform(t_action what) {
    {
        const std::lock_guard lock(tree_mutex);
        actions.push_back(std::move(what));
    }
    ui::wake();
}

void celosia::accessibility::perform(t_action what) { description()->perform(std::move(what)); }

static void act() { // what a reader asked for, one a frame
    using namespace celosia;
    action.what = e_action::none;
    core::reached = 0;
    if (!own)
        return;
    const t_node* node;
    {
        const std::lock_guard lock(tree_mutex);
        std::vector<t_action>& actions = own->actions;
        if (actions.empty())
            return;
        ui::animate(); // the next frame shows what it did, or does the next one
        const t_action& next = actions.front();
        node = tree().find(next.id);
        // what's pressed may open something, which has to be in view for that. it's scrolled there first, in half a second or so
        if (node && node->state & state_hidden && (next.what == e_action::press || next.what == e_action::open) && waited < 60) {
            if (waited++ == 0)
                core::show(node->surface, node->rect);
            return;
        }
        waited = 0;
        action = std::move(actions.front());
        actions.erase(actions.begin());
    }
    if (!node || (node->state & state_disabled && action.what != e_action::show) || (!node->floating && node->level < core::modal_level())) {
        action.what = e_action::none;
        return;
    }
    if (action.what == e_action::show) {
        core::show(node->surface, node->rect);
        return;
    }
    if (action.what == e_action::close) {
        if (node->state & state_open)
            core::close_popups(node->level);
        return;
    }
    if (!node->is_item || (action.what == e_action::open && node->state & state_open)) {
        action.what = e_action::none;
        return;
    }
    if (!node->floating) // like a click on it would
        core::close_popups(node->level);
    if (action.what != e_action::press && action.what != e_action::open)
        core::show(node->surface, node->rect);
    if (action.what == e_action::focus) {
        core::focus(action.id);
        return;
    }
    if (action.what == e_action::select && node->role == e_role::text_box)
        core::edit(action.id);
    core::reached = action.id;
    if (action.what == e_action::press || action.what == e_action::open)
        core::press(action.id);
}

bool celosia::accessibility::given_number(ImGuiID id, double* number) {
    if (action.what != e_action::set_number || action.id != id || core::disabled || core::measuring())
        return false;
    *number = action.number;
    return true;
}

bool celosia::accessibility::given_text(ImGuiID id, std::string* text) {
    if (action.what != e_action::set_text || action.id != id || core::disabled || core::measuring())
        return false;
    *text = action.text;
    return true;
}

bool celosia::accessibility::given_selection(ImGuiID id, int* from, int* to) {
    if (action.what != e_action::select || action.id != id || core::disabled || core::measuring())
        return false;
    *from = action.from;
    *to = action.to;
    return true;
}

static t_tree& building() { return own->trees[1 - own->current]; }

static int add(ImGuiID id, e_role role, const char* label, const t_about& about, int parent) {
    using namespace celosia;
    t_tree& tree = building();
    if (tree.count == (int)tree.nodes.size())
        tree.nodes.emplace_back();
    const int index = tree.count++;
    t_node& node = tree.nodes[index];
    t_node* const in = parent >= 0 ? &tree.nodes[parent] : nullptr;
    if (id == 0) // the how manieth of them in there it is
        id = ImHashData(&in->unnamed, sizeof(in->unnamed), in->id + 1), in->unnamed++;

    node.id = id;
    node.role = role;
    node.state = about.state | (core::disabled ? state_disabled : 0);
    node.name.assign(label ? label : "", label ? render::text::label_end(label) - label : 0);
    node.value = about.value ? about.value : ""; // the strings keep their memory
    node.help = about.help ? about.help : "";
    node.amount = about.amount, node.min = about.min, node.max = about.max, node.step = about.step;
    node.position = about.position, node.count = about.count;
    node.cursor = node.anchor = -1;
    node.rect = node.shown = ImRect();
    node.parent = parent;
    node.first = node.last = node.next = node.previous = -1;
    node.is_item = false;
    node.surface = core::surface() ? core::surface()->id : 0;
    node.level = core::popup_level();
    node.floating = core::surface() && core::surface()->floating;
    node.unnamed = 0;
    if (in) {
        if (in->last >= 0) {
            t_node& before = tree.nodes[in->last];
            before.next = index;
            node.previous = in->last;
            if (node.name.empty() && before.role == e_role::text) // "Name" and then the text box
                node.name = before.name;
        }
        else
            in->first = index;
        in->last = index;
    }
    return index;
}

void celosia::accessibility::item(e_role role, const char* label, const t_about& about) {
    if (!active || core::measuring() || parents.empty() || !core::last.surface)
        return;
    const core::t_last& last = core::last;
    last_node = add(last.id, role, label, about, parents.back());
    t_node& node = building().nodes[last_node];
    const ImRect clip = core::clip_in_window(last.surface);
    node.rect = core::in_window(last.rect);
    node.is_item = last.id != 0;
    if (last.takes_focus)
        node.state |= state_focusable;
    if (!last.surface->shown || !node.rect.Overlaps(clip))
        node.state |= state_hidden;
    else {
        node.shown = node.rect;
        node.shown.ClipWithFull(clip);
    }
}

static t_node* node_of_last() { // the node of the last item, others may have come after it
    using namespace celosia;
    if (!active || core::measuring())
        return nullptr;
    t_tree& tree = building();
    if (core::last.id == 0)
        return last_node >= 0 ? &tree.nodes[last_node] : nullptr;
    for (int i = tree.count - 1; i > 0; i--)
        if (tree.nodes[i].id == core::last.id)
            return &tree.nodes[i];
    return nullptr;
}

void celosia::accessibility::name(const char* text) {
    if (t_node* node = node_of_last())
        node->name = text;
}

void celosia::accessibility::help(const char* text) {
    if (t_node* node = node_of_last(); node && node->name != text)
        node->help = text;
}

void celosia::accessibility::number(float amount, float min, float max, float step) {
    if (t_node* node = node_of_last()) {
        node->role = e_role::number;
        node->amount = amount, node->min = min, node->max = max, node->step = step;
    }
}

void celosia::accessibility::text_state(const std::string& text, int cursor, int anchor) {
    if (t_node* node = node_of_last()) {
        node->value = text;
        node->cursor = cursor;
        node->anchor = anchor;
    }
}

void celosia::accessibility::begin(ImGuiID id, e_role role, const char* label, const t_about& about, e_place place) {
    if (!active || core::measuring() || parents.empty())
        return;
    const int parent = place == place_on_top ? 0 : place == place_in_last && last_node >= 0 ? last_node : parents.back();
    parents.push_back(add(id, role, label, about, parent));
}

void celosia::accessibility::end() {
    if (active && !core::measuring() && parents.size() > 1)
        parents.pop_back();
}

void celosia::accessibility::announce(const char* text, bool now) {
    if (!active)
        return;
    announced = text;
    platform::announce(text, now);
}

void celosia::accessibility::new_frame() {
    const platform::t_preferences& system = platform::preferences();
    less_motion = reduced_motion == on || (reduced_motion == follow_system && system.reduced_motion);
    more_contrast = high_contrast == on || (high_contrast == follow_system && system.high_contrast);

    act();
    active = wanted;
    parents.clear();
    last_node = -1;
    if (active) {
        description();
        building().count = 0;
        parents.push_back(add(root_id, e_role::window, nullptr, {}, -1));
        t_node& root = building().nodes[0];
        root.name.assign(variables::title.name).append(variables::title.accent);
        root.rect = ImRect(ImVec2(0.f, 0.f), ui::size);
        root.level = 0;
        root.floating = false;
    }
}

void celosia::accessibility::end_frame() {
    if (!active)
        return;
    t_tree& tree = building();
    const ImGuiID keyboard = core::keyboard_item();
    for (int i = tree.count - 1; i > 0; i--) { // from the inside out
        t_node& node = tree.nodes[i];
        if (node.is_item && node.id == keyboard)
            node.state |= state_focused;
        if (node.first >= 0) {
            bool hidden = !node.is_item, only_text = true; // it is when all in it are
            ImRect all(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX), shown = all;
            for (int k = node.first; k >= 0; k = tree.nodes[k].next) {
                all.Add(tree.nodes[k].rect);
                if (!(tree.nodes[k].state & state_hidden))
                    shown.Add(tree.nodes[k].shown);
                hidden &= (tree.nodes[k].state & state_hidden) != 0;
                only_text &= tree.nodes[k].role == e_role::text;
            }
            if (!node.is_item && node.rect.GetWidth() <= 0.f)
                node.rect = all;
            if (hidden)
                node.state |= state_hidden;
            else if (!node.is_item)
                node.shown = shown;
            if (node.role == e_role::row && node.name.empty()) // it says what's in it
                for (int k = node.first; k >= 0; k = tree.nodes[k].next) {
                    if (!node.name.empty() && !tree.nodes[k].name.empty())
                        node.name += ", ";
                    node.name += tree.nodes[k].name;
                    if (only_text)
                        tree.nodes[k].state |= state_repeats;
                }
        }
        if (node.name.empty())
            node.name = node.help;
    }

    const auto sort = [&] {
        tree.ids.clear();
        for (int i = 0; i < tree.count; i++)
            tree.ids.push_back({ tree.nodes[i].id, i });
        std::sort(tree.ids.begin(), tree.ids.end());
    };
    sort();
    bool repeated = false;
    for (size_t i = 1; i < tree.ids.size(); i++)
        if (tree.ids[i].first == tree.ids[i - 1].first) { // two widgets with one id, only the first can be used
            t_node& node = tree.nodes[tree.ids[i].second];
            node.id = ImHashData(&i, sizeof(i), node.id);
            node.is_item = false;
            repeated = true;
        }
    if (repeated)
        sort();

    {
        const std::lock_guard lock(tree_mutex);
        own->current = 1 - own->current;
    }
    platform::describe(building(), own->tree());
}

static const celosia::ui::t_kept kept(own, parents, last_node, action, waited, announced);
