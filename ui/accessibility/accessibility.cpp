#include "../ui.h"
#include <algorithm>
#include <climits>
#include <utility>

// the settings, and the description of a frame: a tree of what's on it, made anew every frame while something reads it.
// there are two, the one readers see and the one being made, they change places at the end of the frame

using namespace celosia::accessibility;

static std::atomic<int> wanted = 0; // 1: by the app, 2: by the system's readers
static std::shared_ptr<t_description> own; // of the ui that's worked with, null until something wants it
static std::vector<int> parents;    // what's being filled, the last one is where the next goes
static int last_node = -1;
static t_action action;             // this frame's
static t_id to_show = 0;            // what's to come into view in it
static t_id to_announce = 0;        // see announce_item()
static int waited = 0;              // frames, for what's pressed to scroll into view
static int passed_over = 0;         // frames in which the keyboard went elsewhere
static const t_id root_id = 1;

const t_node* t_tree::find(t_id id) const {
    const auto at = std::lower_bound(ids.begin(), ids.end(), std::pair(id, 0));
    return at != ids.end() && at->first == id ? &nodes[at->second] : nullptr;
}

const t_node* t_tree::focused() const {
    for (int i = 0; i < count; i++)
        if (nodes[i].state & state_focused)
            return &nodes[i];
    return nullptr;
}

const t_node* t_tree::at(t_vec2 pos) const {
    const t_node* found = nullptr;
    int level = -1;
    for (int i = 1; i < count; i++) {
        const t_node& node = nodes[i];
        const int over = node.floating ? INT_MAX : node.level;
        if (over >= level && node.rect.contains(pos) && !(node.state & (state_hidden | state_repeats))) {
            found = &node;
            level = over;
        }
    }
    return found;
}

std::pair<int, int> t_tree::position(const t_node& node) const {
    if (node.role == e_role::heading) // that's its level
        return { 0, 0 };
    if (node.count > 0 || (!can_be_picked(node.role) && node.role != e_role::menu_item))
        return { node.position, node.count };
    std::pair<int, int> out = { 0, 0 };
    for (int i = nodes[node.parent].first; i >= 0; i = nodes[i].next) {
        out.second += nodes[i].role == node.role;
        if (&nodes[i] == &node)
            out.first = out.second;
    }
    return out;
}

bool celosia::accessibility::is_picked_from(e_role role) { return role == e_role::list || role == e_role::choices || role == e_role::tabs || role == e_role::table; }
bool celosia::accessibility::can_be_picked(e_role role) { return role == e_role::option || role == e_role::choice || role == e_role::tab || role == e_role::table_row; }
bool celosia::accessibility::can_press(const t_node& node) { return node.role == e_role::button || node.role == e_role::link || node.role == e_role::column || node.role == e_role::message || (node.role == e_role::menu_item && !(node.state & state_opens)); }
bool celosia::accessibility::can_toggle(const t_node& node) { return node.role == e_role::checkbox || node.role == e_role::toggle || (node.role == e_role::menu_item && node.state & state_checkable); }
bool celosia::accessibility::has_range(const t_node& node) { return (node.role == e_role::slider || node.role == e_role::number || node.role == e_role::progress) && node.max > node.min; }
bool celosia::accessibility::has_text(const t_node& node) { return node.role == e_role::text_box || node.role == e_role::number; }

static const t_node* one_of(const t_tree& tree, const t_node& in, e_role role, int which) { // the nth of them in there, from 0
    for (int i = which < 0 ? -1 : in.first; i >= 0; i = tree.nodes[i].next)
        if (tree.nodes[i].role == role && which-- == 0)
            return &tree.nodes[i];
    return nullptr;
}

int celosia::accessibility::columns_of(const t_tree& tree, const t_node& table) {
    int count = 0;
    for (int i = table.first; i >= 0; i = tree.nodes[i].next)
        count += tree.nodes[i].role == e_role::column;
    return count;
}

const t_node* celosia::accessibility::column_of(const t_tree& tree, const t_node& table, int column) { return one_of(tree, table, e_role::column, column); }

const t_node* celosia::accessibility::row_of(const t_tree& tree, const t_node& table, int row) {
    for (int i = table.first; i >= 0; i = tree.nodes[i].next)
        if (tree.nodes[i].role == e_role::table_row && tree.nodes[i].position - 1 == row)
            return &tree.nodes[i];
    return nullptr;
}

const t_node* celosia::accessibility::cell_of(const t_tree& tree, const t_node& table, int row, int column) {
    const t_node* const in = row_of(tree, table, row);
    return in ? one_of(tree, *in, e_role::cell, column) : nullptr;
}

t_in_table celosia::accessibility::in_table(const t_tree& tree, const t_node& node) {
    t_in_table out;
    for (const t_node* n = &node; !out.table; n = &tree.nodes[n->parent]) {
        if (n->role == e_role::cell)
            out.cell = n;
        else if (n->role == e_role::column)
            out.column = n;
        else if (n->role == e_role::table_row)
            out.row = n;
        else if (n->role == e_role::table)
            out.table = n;
        if (n->parent < 0 && !out.table)
            return {};
    }
    if (out.row)
        out.at_row = out.row->position - 1;
    if (const t_node* const one = out.cell ? out.cell : out.column) {
        out.at_column = 0;
        for (int i = one->previous; i >= 0; i = tree.nodes[i].previous)
            out.at_column += tree.nodes[i].role == one->role;
    }
    if (out.cell)
        out.column = column_of(tree, *out.table, out.at_column);
    return out;
}

const t_node* celosia::accessibility::suggested(const t_tree& tree) {
    if (const t_node* const box = tree.focused(); box && has_text(*box))
        for (int i = tree.count - 1; i > 0; i--)
            if (const t_node& node = tree.nodes[i]; node.role == e_role::option && node.floating && node.state & state_picked)
                return &node;
    return nullptr;
}

std::shared_ptr<t_description> celosia::accessibility::description() {
    if (!own)
        own = std::make_shared<t_description>();
    return own;
}

const t_tree& celosia::accessibility::tree() { return description()->tree(); }

static void want(int who, bool on) {
    if (((on ? wanted.fetch_or(who) : wanted.fetch_and(~who)) & who) != (on ? who : 0))
        celosia::ui::wake();
}
void celosia::accessibility::listen(bool always) { want(1, always); }
void celosia::accessibility::system_asks(bool on) { want(2, on); }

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
    core::reached = to_show = 0;
    if (!own)
        return;
    const t_node* node;
    {
        const std::lock_guard lock(tree_mutex);
        std::vector<t_action>& actions = own->actions;
        if (actions.empty())
            return;
        const style::scoped who(core::costs::because, "what a screen reader does");
        ui::animate(); // the next frame shows what it did, or does the next one
        const t_action& next = actions.front();
        node = tree().find(next.id);
        // what's pressed may open something, which has to be in view for that. it's scrolled there first, in half a second or so
        if (node && node->state & state_hidden && (next.what == e_action::press || next.what == e_action::open || next.what == e_action::pick_more) && waited < 60) {
            if (waited++ == 0) {
                core::show(node->surface, node->rect);
                to_show = node->id;
            }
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
        to_show = node->id;
        return;
    }
    if (action.what == e_action::close && !can_press(*node)) { // what it opened is a popup
        if (node->state & state_open)
            core::close_popups(node->level);
        return;
    }
    if (!node->is_item || (action.what == e_action::open && node->state & state_open) || (action.what == e_action::close && !(node->state & state_open))) {
        action.what = e_action::none;
        return;
    }
    if (!node->floating) // like a click on it would
        core::close_popups(node->level);
    const bool pressed = action.what == e_action::press || action.what == e_action::open || action.what == e_action::close || action.what == e_action::pick_more;
    if (!pressed) {
        core::show(node->surface, node->rect);
        to_show = node->id;
    }
    if (action.what == e_action::focus) {
        core::focus(action.id);
        return;
    }
    if (action.what == e_action::select && node->role == e_role::text_box)
        core::edit(action.id);
    core::reached = action.id;
    if (pressed)
        core::press(action.id);
}

bool celosia::accessibility::given_number(t_id id, double* number) {
    if (action.what != e_action::set_number || action.id != id || core::disabled || core::measuring())
        return false;
    *number = action.number;
    return true;
}

bool celosia::accessibility::given_text(t_id id, std::string* text) {
    if (action.what != e_action::set_text || action.id != id || core::disabled) // also while it's measured, a text area can be as tall as its text
        return false;
    *text = action.text;
    return true;
}

bool celosia::accessibility::given_selection(t_id id, int* from, int* to) {
    if (action.what != e_action::select || action.id != id || core::disabled || core::measuring())
        return false;
    *from = action.from;
    *to = action.to;
    return true;
}

bool celosia::accessibility::given_more(t_id id) { return action.what == e_action::pick_more && action.id == id && !core::disabled && !core::measuring(); }

static t_tree& building() { return own->trees[1 - own->current]; }

int celosia::accessibility::described() { return active && own ? building().count : 0; }

bool celosia::accessibility::wanted_in_view(int since) {
    for (int i = since; to_show && active && i < building().count; i++)
        if (building().nodes[i].id == to_show)
            return true;
    return false;
}

static int add(t_id id, e_role role, const char* label, const t_about& about, int parent) {
    using namespace celosia;
    t_tree& tree = building();
    if (tree.count == (int)tree.nodes.size())
        tree.nodes.emplace_back();
    const int index = tree.count++;
    t_node& node = tree.nodes[index];
    t_node* const in = parent >= 0 ? &tree.nodes[parent] : nullptr;
    if (id == 0) // the how manieth of them in there it is
        id = hash_of(in->unnamed, in->id + 1), in->unnamed++;

    node.id = id;
    node.role = role;
    node.state = about.state | (core::disabled ? state_disabled : 0);
    node.name.assign(label ? label : "", label ? render::text::label_end(label) - label : 0);
    node.value = about.value ? about.value : ""; // the strings keep their memory
    node.help = about.help ? about.help : "";
    node.amount = about.amount, node.min = about.min, node.max = about.max, node.step = about.step;
    node.position = about.position, node.count = about.count;
    node.cursor = node.anchor = -1;
    node.rect = node.shown = t_rect();
    node.parent = parent;
    node.first = node.last = node.next = node.previous = -1;
    node.is_item = false;
    node.surface = core::surface() ? core::surface()->id : 0;
    node.level = core::popup_level();
    node.floating = core::surface() && core::surface()->floating;
    node.unnamed = 0;
    node.repeated = false;
    if (in) {
        if (in->last >= 0) {
            t_node& before = tree.nodes[in->last];
            before.next = index;
            node.previous = in->last;
            if (node.name.empty() && before.role == e_role::text) // "Name" and then the text box
                node.name = before.name;
        }
        else {
            in->first = index;
            if (node.name.empty() && in->role == e_role::cell) // a switch in the column "Shared"
                node.name = in->help;
        }
        in->last = index;
    }
    return index;
}

static void place(t_node* node, const t_rect& rect, const celosia::core::t_surface* surface, const t_rect& clip) {
    node->rect = celosia::core::in_window(rect);
    if (node->state & state_hidden || !surface->shown || !node->rect.overlaps(clip))
        node->state |= state_hidden;
    else {
        node->shown = node->rect;
        node->shown.clip_inside(clip);
    }
}

void celosia::accessibility::item(e_role role, const char* label, const t_about& about) {
    if (!active || core::measuring() || parents.empty() || !core::last.surface)
        return;
    const core::t_last& last = core::last;
    last_node = add(last.id, role, label, about, parents.back());
    t_node& node = building().nodes[last_node];
    if (core::costs::describing > 0)
        core::costs::item(node.id);
    node.is_item = last.id != 0;
    if (last.takes_focus)
        node.state |= state_focusable;
    place(&node, last.rect, last.surface, core::clip_in_window(last.surface));
    if (watcher)
        watcher(last_node, node);
}

static t_node* node_of_last() { // the node of the last item, others may have come after it
    using namespace celosia;
    if (!active || core::measuring())
        return nullptr;
    t_tree& tree = building();
    if (core::last.id == 0) { // the last one that was described may be another one
        const t_rect rect = core::in_window(core::last.rect);
        t_node* const node = last_node >= 0 ? &tree.nodes[last_node] : nullptr;
        return node && node->rect.min == rect.min && node->rect.max == rect.max ? node : nullptr;
    }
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

void celosia::accessibility::begin(t_id id, e_role role, const char* label, const t_about& about, e_place place) {
    if (!active || core::measuring() || parents.empty())
        return;
    const int parent = place == place_on_top ? 0 : place == place_in_last && last_node >= 0 ? last_node : parents.back();
    parents.push_back(add(id, role, label, about, parent));
    if (watcher)
        watcher(parents.back(), building().nodes[parents.back()]);
}

void celosia::accessibility::begin_last() {
    if (!active || core::measuring() || parents.empty())
        return;
    parents.push_back(last_node >= 0 ? last_node : parents.back());
}

void celosia::accessibility::end() {
    if (!active || core::measuring() || parents.size() < 2)
        return;
    parents.pop_back();
    drawing();
}

void celosia::accessibility::extent(const t_rect& rect) {
    if (!active || core::measuring() || parents.size() < 2 || !core::surface())
        return;
    t_node& node = building().nodes[parents.back()];
    const core::t_surface* const surface = core::surface();
    place(&node, rect, surface, surface->kind == core::t_surface::scroll_area ? core::clip_in_window(surface) : t_rect(t_vec2(0.f, 0.f), ui::display_size)); // a popup's own clip is only for what's in it
    if (watcher)
        watcher(parents.back(), node);
}

void celosia::accessibility::drawing(t_id id) {
    if (!watcher || !active || core::measuring() || parents.empty())
        return;
    const t_tree& tree = building();
    int index = id ? tree.count - 1 : parents.back();
    while (id && index > 0 && tree.nodes[index].id != id)
        index--;
    watcher(index, tree.nodes[index]);
}

t_id celosia::accessibility::last_described() { return watcher && active && building().count > 0 ? building().nodes[building().count - 1].id : 0; }

void celosia::accessibility::announce(const char* text, bool now) {
    if (!active || core::trial)
        return;
    announced = text;
    platform::announce(text, now);
}

void celosia::accessibility::announce_item(t_id id) {
    if (active && !core::trial)
        to_announce = id;
}

void celosia::accessibility::new_frame() {
    const platform::t_preferences& system = platform::preferences();
    less_motion = reduced_motion == on || (reduced_motion == follow_system && system.reduced_motion);
    more_contrast = high_contrast == on || (high_contrast == follow_system && system.high_contrast);

    if (core::trial) // what a reader asked for is done
        action.what = e_action::none, core::reached = to_show = 0;
    else
        act();
    active = wanted != 0 || core::costs::describing > 0 || watched;
    if (!active && own && own->tree().count > 0 && !core::costs::counting) { // it says nothing anymore, rather than what was there
        const std::lock_guard lock(tree_mutex);
        for (t_tree& tree : own->trees) {
            tree.count = 0;
            tree.ids.clear();
        }
    }
    parents.clear();
    last_node = -1;
    if (active) {
        description();
        building().count = 0;
        parents.push_back(add(root_id, e_role::window, nullptr, {}, -1));
        t_node& root = building().nodes[0];
        root.name.assign(variables::title.name).append(variables::title.accent);
        root.rect = t_rect(t_vec2(0.f, 0.f), ui::size);
        root.level = 0;
        root.floating = false;
    }
}

void celosia::accessibility::end_frame(bool stayed) {
    if (!active || core::trial)
        return;
    // what the keyboard goes to was drawn before what brought it there was: a combo still says that it's open, and what was picked
    // before. the next frame has that right, so this one isn't shown to anybody
    if (!stayed && own->tree().count > 0 && passed_over < 3) {
        passed_over++;
        return;
    }
    passed_over = 0;
    t_tree& tree = building();
    const t_id keyboard = core::keyboard_item();
    for (int i = tree.count - 1; i > 0; i--) { // from the inside out
        t_node& node = tree.nodes[i];
        if (node.is_item && node.id == keyboard)
            node.state |= state_focused;
        if (node.first >= 0) {
            bool hidden = !node.is_item, only_text = true; // it is when all in it are
            t_rect all(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX), shown = all;
            for (int k = node.first; k >= 0; k = tree.nodes[k].next) {
                all.add(tree.nodes[k].rect);
                if (!(tree.nodes[k].state & state_hidden))
                    shown.add(tree.nodes[k].shown);
                hidden &= (tree.nodes[k].state & state_hidden) != 0;
                only_text &= tree.nodes[k].role == e_role::text;
            }
            if (node.is_item || node.rect.width() <= 0.f) { // extent() didn't say where it is
                if (hidden)
                    node.state |= state_hidden;
                else if (!node.is_item)
                    node.shown = shown;
                if (!node.is_item)
                    node.rect = all;
            }
            const bool cell = node.role == e_role::cell;
            if ((cell || node.role == e_role::row || node.role == e_role::table_row) && node.name.empty()) // it says what's in it, a cell only the texts
                for (int k = node.first; k >= 0; k = tree.nodes[k].next) {
                    if (cell && tree.nodes[k].role != e_role::text)
                        continue;
                    if (!node.name.empty() && !tree.nodes[k].name.empty())
                        node.name += ", ";
                    node.name += tree.nodes[k].name;
                    if (only_text)
                        tree.nodes[k].state |= state_repeats;
                }
        }
        if (node.name.empty() && node.role != e_role::cell) // an empty one is just that
            node.name = node.help;
    }

    const auto sort = [&] {
        tree.ids.clear();
        for (int i = 0; i < tree.count; i++)
            tree.ids.push_back({ tree.nodes[i].id, i });
        std::sort(tree.ids.begin(), tree.ids.end());
    };
    sort();
    int repeated = 0, in_all = 0;
    for (size_t i = 1; i < tree.ids.size(); i++) {
        repeated = tree.ids[i].first == tree.ids[i - 1].first ? repeated + 1 : 0;
        if (repeated == 0)
            continue;
        t_node& node = tree.nodes[tree.ids[i].second]; // two widgets with one id, only the first can be used
        node.id = repeated_id(node.id, repeated);
        node.is_item = false;
        node.repeated = true;
        in_all++;
    }
    if (in_all > 0)
        sort();

    {
        const std::lock_guard lock(tree_mutex);
        own->current = 1 - own->current;
    }
    platform::describe(building(), own->tree());
    if (const t_node* const node = tree.find(std::exchange(to_announce, 0)))
        announce(node->name.c_str(), true);
}

static const celosia::ui::t_kept kept(own, parents, last_node, action, to_show, to_announce, waited, passed_over, announced, watched, watcher);
