#include "atspi.h"

#ifdef _WIN32 // it's linux' own
void celosia_glfw::atspi::follow(int) {}
void celosia_glfw::atspi::describe(GLFWwindow*) {}
void celosia_glfw::atspi::typed_at(GLFWwindow*, const t_rect*) {}
void celosia_glfw::atspi::announce(GLFWwindow*, const char*, bool) {}
void celosia_glfw::atspi::close_window(GLFWwindow*) {}
void celosia_glfw::atspi::close() {}
#else
#include "dbus.h"
#include "desktop.h"
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <climits>
#include <clocale>
#include <condition_variable>
#include <cstdlib>
#include <map>
#include <set>
#include <system_error>
#include <utility>
#include <vector>

// at-spi, what orca and other screen readers read apps with. they have a bus of their own, on which every app answers questions
// about itself, its windows and everything in them. each of those has a path that only says which window it is and the id in
// there, the rest is looked up in the window's accessibility::t_description when somebody asks. that's done by the connection's
// thread, which also compares the frames and tells what changed, so the ui never waits for a reader.
// there's no connection until the user turned screen readers on, and nothing is described until one asks or listens

using namespace celosia;
using namespace celosia_glfw::dbus;
using accessibility::e_role;
using accessibility::t_node;
using accessibility::t_tree;
using clock_type = std::chrono::steady_clock;

namespace {
    struct t_window { // as the ui's thread left it, with accessibility::tree_mutex
        GLFWwindow* handle;
        int number; // in the paths
        std::shared_ptr<accessibility::t_description> description;
        t_vec2 pos;            // on the screen
        t_rect cursor;         // where text is typed, in the window
        bool active = false;   // it has the keyboard
        unsigned int frame = 0; // how many were described
    };
    struct t_known { // what the readers were told about one, for the connection's thread
        t_tree tree, next;     // the last one that was compared, and the one to compare it with
        bool active = false;
        t_id focus = 0;
        unsigned int frame = 0;
        clock_type::time_point when;
    };
}

static std::vector<t_window> open_windows; // with accessibility::tree_mutex, only while they're described
static bool wanted = false;                // as well, they are
static int opened = 0;
static int app_windows = 0;                // how many it has, whether they are or not
static std::condition_variable described;  // another one was

// for the readers' connection's thread
static std::map<int, t_known> known;       // by the window's number
static std::set<std::string, std::less<>> asking; // who asked something, until they're gone
static bool listened = false;              // somebody wants to know what changes
static uint32_t listeners_asked = 0;
static clock_type::time_point since;      // they're described
static bool embedded = false;
static std::string registry;               // who that is on the bus
static int app_id = 0;                    // it wants to be asked for what it said itself
static std::string language;              // LC_MESSAGES

static std::atomic<bool> lost = false;     // the connection
static t_connection readers;               // last, so it's closed before the rest is gone

static const char* const root_path = "/org/a11y/atspi/accessible/root", * const nobody = "/org/a11y/atspi/null", * const cache_path = "/org/a11y/atspi/cache";
static constexpr std::string_view family = "org.a11y.atspi.", path_begin = "/org/a11y/atspi/accessible/";
static const t_id window_id = 1; // the first node, see accessibility.cpp

// what something is to them

namespace {
    enum e_interface : unsigned int { of_all = 1, of_app = 2, of_place = 4, of_action = 8, of_value = 16, of_text = 32, of_editable = 64, of_selection = 128, of_table = 256, of_cell = 512 };
    enum e_at_role {
        role_check_box = 7, role_check_menu_item = 8, role_column_header = 10, role_combo_box = 11, role_dialog = 16, role_frame = 23, role_image = 27, role_label = 29, role_list = 31, role_list_item = 32,
        role_menu = 33, role_menu_item = 35, role_page_tab = 37, role_page_tab_list = 38, role_panel = 39, role_password_text = 40, role_progress_bar = 42, role_push_button = 43,
        role_radio_button = 44, role_slider = 51, role_spin_button = 52, role_table = 55, role_table_cell = 56, role_text = 61, role_toggle_button = 62, role_application = 75, role_entry = 79, role_heading = 83, role_link = 88,
        role_table_row = 90, role_list_box = 98, role_notification = 101,
    };
    enum e_at_state {
        state_active = 1, state_checked = 4, state_collapsed = 5, state_editable = 7, state_enabled = 8, state_expandable = 9, state_expanded = 10, state_focusable = 11, state_focused = 12,
        state_modal = 16, state_multi_line = 17, state_multiselectable = 18, state_pressed = 20, state_selectable = 22, state_selected = 23, state_sensitive = 24, state_showing = 25,
        state_single_line = 26, state_visible = 30, state_indeterminate = 32, state_selectable_text = 38, state_checkable = 41, state_has_popup = 42, state_read_only = 43,
    };
    struct t_name { int number; const char* name; };
}
static const t_name interface_names[] = { { of_all, "Accessible" }, { of_app, "Application" }, { of_place, "Component" }, { of_action, "Action" }, { of_value, "Value" }, { of_text, "Text" }, { of_editable, "EditableText" }, { of_selection, "Selection" }, { of_table, "Table" }, { of_cell, "TableCell" } };
static const t_name state_names[] = {
    { state_active, "active" }, { state_checked, "checked" }, { state_collapsed, "collapsed" }, { state_editable, "editable" }, { state_enabled, "enabled" }, { state_expandable, "expandable" },
    { state_expanded, "expanded" }, { state_focusable, "focusable" }, { state_modal, "modal" }, { state_multi_line, "multi-line" }, { state_pressed, "pressed" }, { state_selectable, "selectable" },
    { state_selected, "selected" }, { state_sensitive, "sensitive" }, { state_showing, "showing" }, { state_indeterminate, "indeterminate" }, { state_checkable, "checkable" }, { state_has_popup, "has-popup" }, { state_read_only, "read-only" },
}; // the ones that change. the focus is told by itself

static bool is(const t_node& node, unsigned int state) { return (node.state & state) != 0; }

static t_name role_of(const t_node* of) { // null is the app
    if (!of)
        return { role_application, "application" };
    const t_node& node = *of;
    switch (node.role) {
    case e_role::window: return { role_frame, "frame" };
    case e_role::text: return { role_label, "label" };
    case e_role::image: return { role_image, "image" };
    case e_role::button: case e_role::color: return { role_push_button, "push button" };
    case e_role::checkbox: return { role_check_box, "check box" };
    case e_role::toggle: return { role_toggle_button, "toggle button" };
    case e_role::slider: return { role_slider, "slider" };
    case e_role::number: return { role_spin_button, "spin button" };
    case e_role::text_box:
        if (is(node, accessibility::state_password))
            return { role_password_text, "password text" };
        return is(node, accessibility::state_lines) ? t_name{ role_text, "text" } : t_name{ role_entry, "entry" };
    case e_role::progress: return { role_progress_bar, "progress bar" };
    case e_role::combo: return { role_combo_box, "combo box" };
    case e_role::list: return node.count > 0 ? t_name{ role_list, "list" } : t_name{ role_list_box, "list box" }; // how many rows there are, or options to pick from
    case e_role::option: case e_role::row: return { role_list_item, "list item" };
    case e_role::table: return { role_table, "table" };
    case e_role::column: return { role_column_header, "column header" };
    case e_role::table_row: return { role_table_row, "table row" };
    case e_role::cell: return { role_table_cell, "table cell" };
    case e_role::choice: return { role_radio_button, "radio button" };
    case e_role::tabs: return { role_page_tab_list, "page tab list" };
    case e_role::tab: return { role_page_tab, "page tab" };
    case e_role::menu: return { role_menu, "menu" };
    case e_role::menu_item: return is(node, accessibility::state_checkable) ? t_name{ role_check_menu_item, "check menu item" } : t_name{ role_menu_item, "menu item" };
    case e_role::dialog: return { role_dialog, "dialog" };
    case e_role::message: return { role_notification, "notification" };
    case e_role::heading: return { role_heading, "heading" };
    case e_role::link: return { role_link, "link" };
    case e_role::group: case e_role::choices: break; // the one a radio button is in is looked for among the panels
    }
    return { role_panel, "panel" };
}

static uint64_t states_of(const t_node& node, bool active) { // active: the window it's in
    const auto when = [](bool on, e_at_state state) { return on ? 1ull << state : 0ull; };
    const auto has = [&](unsigned int ours, e_at_state state) { return when(is(node, ours), state); };
    const bool usable = !is(node, accessibility::state_disabled), opens = is(node, accessibility::state_opens), text = accessibility::has_text(node), fixed = is(node, accessibility::state_read_only);
    const bool picked = is(node, accessibility::state_picked), choice = node.role == e_role::choice; // a radio button is checked, everything else selected. both would be read twice
    return when(true, state_visible) | when(usable, state_enabled) | when(usable, state_sensitive) | when(!is(node, accessibility::state_hidden), state_showing)
        | has(accessibility::state_focusable, state_focusable) | when(active && is(node, accessibility::state_focused), state_focused)
        | when(node.role == e_role::window && active, state_active) | when(node.role == e_role::dialog, state_modal)
        | when(accessibility::can_toggle(node) || choice, state_checkable) | when(choice && picked, state_checked)
        | has(accessibility::state_on, node.role == e_role::toggle ? state_pressed : state_checked)
        | when(node.role == e_role::progress && !accessibility::has_range(node), state_indeterminate)
        | when(accessibility::can_be_picked(node.role) && !choice, state_selectable) | when(picked && !choice, state_selected) | has(accessibility::state_many, state_multiselectable)
        | when(opens, state_expandable) | when(opens && !accessibility::can_press(node), state_has_popup) | has(accessibility::state_open, state_expanded) | when(opens && !is(node, accessibility::state_open), state_collapsed)
        | when(text && !fixed, state_editable) | when(text && fixed, state_read_only) | when(text, state_selectable_text)
        | when(text, is(node, accessibility::state_lines) ? state_multi_line : state_single_line);
}

static const char* action_of(const t_node& node) { // null when it has none
    if (accessibility::can_press(node))
        return "click";
    if (accessibility::can_toggle(node))
        return "toggle";
    if (accessibility::can_be_picked(node.role))
        return "select";
    return is(node, accessibility::state_opens) ? is(node, accessibility::state_open) ? "close" : "open" : nullptr;
}

static unsigned int interfaces_of(const t_node* node) { // null is the app
    if (!node)
        return of_all | of_app;
    unsigned int all = of_all | of_place;
    if (action_of(*node))
        all |= of_action;
    if (accessibility::has_range(*node))
        all |= of_value;
    if (accessibility::has_text(*node) || node->role == e_role::combo) // that's where they look for what's picked
        all |= of_text;
    if (accessibility::has_text(*node) && !is(*node, accessibility::state_read_only))
        all |= of_editable;
    if (accessibility::is_picked_from(node->role) && node->role != e_role::choices && node->role != e_role::table && node->count == 0)
        all |= of_selection;
    if (node->role == e_role::table)
        all |= of_table;
    if (node->role == e_role::cell)
        all |= of_cell;
    return all;
}

// what's in it. what only repeats a part of its name isn't there for them
static int skip_repeats(const t_tree& tree, int i) {
    while (i >= 0 && is(tree.nodes[i], accessibility::state_repeats))
        i = tree.nodes[i].next;
    return i;
}
static int first_in(const t_tree& tree, const t_node& node) { return skip_repeats(tree, node.first); }
static int after(const t_tree& tree, int i) { return skip_repeats(tree, tree.nodes[i].next); }
static int count_in(const t_tree& tree, const t_node& node) {
    int count = 0;
    for (int i = first_in(tree, node); i >= 0; i = after(tree, i))
        count++;
    return count;
}
static int index_of(const t_tree& tree, const t_node& node) { // in what it's in
    int index = 0;
    for (int i = node.previous; i >= 0; i = tree.nodes[i].previous)
        index += !is(tree.nodes[i], accessibility::state_repeats);
    return index;
}

static std::string path_of(int window, t_id id) { return std::string(path_begin) + std::to_string(window) + "/" + std::to_string(id); }

static void write_object(t_writer& out, const std::string& path) { // (so)
    out.align(8);
    out.text(readers.name);
    out.text(path);
}

// the questions

namespace {
    struct t_question {
        t_reader in = {};
        t_writer out = {};
        const t_window* window = nullptr; // null when it's about the app
        const t_tree* tree = nullptr;
        const t_node* node = nullptr;

        int number() { return in.number<int32_t>(); }
        void answer(int value) { out.number((int32_t)value); }
        void answer(uint32_t value) { out.number(value); }
        void answer(bool value) { out.number((uint32_t)value); }
        void answer(double value) { out.number(value); }
        void answer(std::string_view value) { out.text(value); }
        void answer(const char* value) { out.text(value); }
        void answer_node(const t_node* of) { write_object(out, of ? path_of(window->number, of->id) : nobody); } // null: nobody
        void answer_node(int index) { answer_node(index >= 0 ? &tree->nodes[index] : nullptr); }

        bool perform(accessibility::t_action action) const { // in one of the next frames
            if (is(*node, accessibility::state_disabled))
                return false;
            action.id = node->id;
            window->description->actions.push_back(std::move(action)); // like perform(), but tree_mutex is locked already
            ui::wake();
            return true;
        }
    };
    struct t_known_question { const char* interface, * member, * takes, * gives; void (*answer)(t_question& q); }; // takes: null for a property
}

static int child_at(const t_question& q, int index) { // -1: there's none
    int i = first_in(*q.tree, *q.node);
    for (; i >= 0 && index > 0; index--)
        i = after(*q.tree, i);
    return index < 0 ? -1 : i;
}

static t_vec2 corner_of(const t_question& q, uint32_t kind) { // where the places they ask for are counted from: the screen, the window or what it's in
    if (kind == 0)
        return t_vec2(0.f, 0.f) - q.window->pos;
    return kind == 2 && q.node->parent >= 0 ? q.tree->nodes[q.node->parent].rect.min : t_vec2(0.f, 0.f);
}
static void answer_rect(t_question& q, const t_rect& rect, uint32_t kind) {
    const t_vec2 from = corner_of(q, kind);
    for (const float value : { rect.min.x - from.x, rect.min.y - from.y, rect.width(), rect.height() })
        q.answer((int)value);
}
static t_vec2 place_asked(t_question& q) { // x, y and what they're counted from
    const float x = (float)q.number(), y = (float)q.number();
    return t_vec2(x, y) + corner_of(q, q.in.number<uint32_t>());
}

// text: they count letters, the ui bytes
static int cursor_of(const t_node& node) { return node.cursor < 0 ? 0 : letters_of(node.value, node.cursor); }
static bool select(t_question& q, int from, int to) {
    return accessibility::has_text(*q.node) && q.perform({ .what = accessibility::e_action::select, .from = bytes_of(q.node->value, from), .to = bytes_of(q.node->value, to) });
}
static bool replace(t_question& q, int from, int to, std::string_view with) {
    std::string text = q.node->value;
    const int begin = bytes_of(text, smaller(from, to)), end = bytes_of(text, larger(from, to));
    if (is(*q.node, accessibility::state_password)) // what's in there isn't known here
        return false;
    text.replace((size_t)begin, (size_t)(end - begin), with);
    return q.perform({ .what = accessibility::e_action::set_text, .text = std::move(text) });
}
static std::pair<int, int> part_at(const std::string& text, int at, uint32_t size) { // in bytes. size: a letter, a word, a sentence, a line, a paragraph
    if (size <= 1)
        return accessibility::word_at(text, at, size == 0);
    const size_t before = at > 0 ? text.rfind('\n', (size_t)at - 1) : std::string::npos, after = text.find('\n', (size_t)at);
    return { before == std::string::npos ? 0 : (int)before + 1, after == std::string::npos ? (int)text.size() : (int)after + 1 };
}
static void answer_part(t_question& q, std::pair<int, int> part) {
    const std::string& text = q.node->value;
    q.answer(std::string_view(text).substr((size_t)part.first, (size_t)(part.second - part.first)));
    q.answer(letters_of(text, part.first));
    q.answer(letters_of(text, part.second));
}
static uint32_t size_of_boundary(uint32_t boundary) { return boundary == 0 ? 0 : boundary <= 2 ? 1 : boundary <= 4 ? 2 : 3; } // the older way to say it: where one starts or ends
template<int by> static void answer_text(t_question& q) { // the part at a letter, or the one before or after that
    const std::string& text = q.node->value;
    const int at = bytes_of(text, q.number());
    const uint32_t size = by == 0 ? q.in.number<uint32_t>() : size_of_boundary(q.in.number<uint32_t>());
    std::pair<int, int> part = part_at(text, at, size);
    if (by == -1)
        part = part.first > 0 ? part_at(text, part.first - 1, size) : std::pair(0, 0);
    if (by == 1)
        part = part_at(text, part.second, size);
    answer_part(q, part);
}
static void answer_no_looks(t_question& q, bool range) { // a{ss} and what it's for: all of it
    q.out.end_array(q.out.begin_array(8));
    if (range) {
        q.answer(0);
        q.answer(letters_of(q.node->value, (int)q.node->value.size()));
    }
}
static void answer_letter_rect(t_question& q, int at, uint32_t kind) { // it's only known where the cursor is
    const bool there = is(*q.node, accessibility::state_focused) && q.node->cursor >= 0 && at == cursor_of(*q.node) && q.window->cursor.height() > 0.f;
    answer_rect(q, there ? q.window->cursor : q.node->rect, kind);
}

static std::vector<int> picked_in(const t_question& q) { // the indices of the nodes
    std::vector<int> out;
    for (int i = first_in(*q.tree, *q.node); i >= 0; i = after(*q.tree, i))
        if (is(q.tree->nodes[i], accessibility::state_picked))
            out.push_back(i);
    return out;
}

static std::string_view help_of(const t_node* node) { // or its value, when that has no other place: a color, or how a column is sorted
    if (!node || node->role == e_role::cell) // that's its column, which they find by themselves
        return "";
    if (!node->value.empty() && !(interfaces_of(node) & (of_value | of_text)))
        return node->value;
    return node->help != node->name ? std::string_view(node->help) : "";
}

// tables. their cells have numbers, as if all of the rows were there. the names of the columns come first, they're in no row
static int cell_number(const t_question& q, int row, int column) {
    const int columns = accessibility::columns_of(*q.tree, *q.node);
    const int64_t number = ((int64_t)row + 1) * columns + column;
    return row >= 0 && row < q.node->count && column >= 0 && column < columns && number <= INT_MAX ? (int)number : -1;
}
static std::pair<int, int> place_of_cell(const t_question& q, int number) { // -1 when there's none
    const int columns = accessibility::columns_of(*q.tree, *q.node);
    return number >= 0 && columns > 0 && number / columns <= q.node->count ? std::pair(number / columns - 1, number % columns) : std::pair(-1, -1);
}
static bool is_row_picked(const t_question& q, int row) {
    const t_node* const node = accessibility::row_of(*q.tree, *q.node, row);
    return node && is(*node, accessibility::state_picked);
}
static bool pick_row(t_question& q, int row, bool on) { // along with the others when several can be
    const t_node* const node = accessibility::row_of(*q.tree, *q.node, row);
    if (!node || is(*node, accessibility::state_picked) == on)
        return node != nullptr;
    const bool many = is(*q.node, accessibility::state_many);
    q.node = node;
    return (on || many) && q.perform({ .what = many ? accessibility::e_action::pick_more : accessibility::e_action::press });
}
static void answer_place(t_question& q) { // of a cell: itself, and how many it takes
    const accessibility::t_in_table place = accessibility::in_table(*q.tree, *q.node);
    for (const int value : { place.at_row, place.at_column, 1, 1 })
        q.answer(value);
}

static int index_in_parent(const t_question& q) { return !q.node ? -1 : q.node->parent >= 0 ? index_of(*q.tree, *q.node) : (int)(q.window - open_windows.data()); }

static void write_parent(t_question& q) {
    if (!q.node) { // the app is in the desktop, which is the registry's
        q.out.align(8);
        q.answer(registry);
        q.answer(root_path);
    }
    else if (q.node->parent >= 0)
        q.answer_node(q.node->parent);
    else
        write_object(q.out, root_path);
}

static void write_states(t_question& q) {
    const uint64_t states = q.node ? states_of(*q.node, q.window->active) : 0;
    const t_writer::t_array all = q.out.begin_array(4);
    q.answer((uint32_t)states);
    q.answer((uint32_t)(states >> 32));
    q.out.end_array(all);
}

static void write_interfaces(t_question& q) {
    const unsigned int has = interfaces_of(q.node);
    const t_writer::t_array all = q.out.begin_array(4);
    for (const t_name& interface : interface_names)
        if (has & (unsigned int)interface.number)
            q.answer(std::string(family) + interface.name);
    q.out.end_array(all);
}

static const t_known_question questions[] = { // the app has no node
    { "Accessible", "Name", nullptr, "s", [](t_question& q) { q.answer(q.node ? q.node->name : program_invocation_short_name); } },
    { "Accessible", "Description", nullptr, "s", [](t_question& q) { q.answer(help_of(q.node)); } },
    { "Accessible", "HelpText", nullptr, "s", [](t_question& q) { q.answer(""); } }, // orca would read it after the description
    { "Accessible", "Parent", nullptr, "(so)", [](t_question& q) { write_parent(q); } },
    { "Accessible", "ChildCount", nullptr, "i", [](t_question& q) { q.answer(q.node ? count_in(*q.tree, *q.node) : (int)open_windows.size()); } },
    { "Accessible", "Locale", nullptr, "s", [](t_question& q) { q.answer(language); } },
    { "Accessible", "AccessibleId", nullptr, "s", [](t_question& q) { q.answer(""); } },
    { "Accessible", "GetChildAtIndex", "i", "(so)", [](t_question& q) {
        const int index = q.number();
        if (q.node)
            q.answer_node(child_at(q, index));
        else
            write_object(q.out, index >= 0 && index < (int)open_windows.size() ? path_of(open_windows[index].number, window_id) : nobody);
    } },
    { "Accessible", "GetChildren", "", "a(so)", [](t_question& q) {
        const t_writer::t_array all = q.out.begin_array(8);
        if (!q.node)
            for (const t_window& window : open_windows)
                write_object(q.out, path_of(window.number, window_id));
        for (int i = q.node ? first_in(*q.tree, *q.node) : -1; i >= 0; i = after(*q.tree, i))
            q.answer_node(i);
        q.out.end_array(all);
    } },
    { "Accessible", "GetIndexInParent", "", "i", [](t_question& q) { q.answer(index_in_parent(q)); } },
    { "Accessible", "GetRelationSet", "", "a(ua(so))", [](t_question& q) { q.out.end_array(q.out.begin_array(8)); } },
    { "Accessible", "GetRole", "", "u", [](t_question& q) { q.answer((uint32_t)role_of(q.node).number); } },
    { "Accessible", "GetRoleName", "", "s", [](t_question& q) { q.answer(role_of(q.node).name); } },
    { "Accessible", "GetLocalizedRoleName", "", "s", [](t_question& q) { q.answer(role_of(q.node).name); } },
    { "Accessible", "GetState", "", "au", [](t_question& q) { write_states(q); } },
    { "Accessible", "GetInterfaces", "", "as", [](t_question& q) { write_interfaces(q); } },
    { "Accessible", "GetApplication", "", "(so)", [](t_question& q) { write_object(q.out, root_path); } },
    { "Accessible", "GetAttributes", "", "a{ss}", [](t_question& q) {
        const t_writer::t_array all = q.out.begin_array(8);
        const auto attribute = [&](std::string_view name, std::string_view value) {
            q.out.align(8);
            q.answer(name);
            q.answer(value);
        };
        attribute("toolkit", "CelosUI");
        if (q.node && q.node->role == e_role::toggle)
            attribute("xml-roles", "switch");
        if (q.node && q.node->role == e_role::heading)
            attribute("level", std::to_string(q.node->position));
        const auto [position, count] = q.node ? q.tree->position(*q.node) : std::pair(0, 0);
        if (position > 0)
            attribute("posinset", std::to_string(position));
        if (count > 0)
            attribute("setsize", std::to_string(count));
        q.out.end_array(all);
    } },

    { "Application", "ToolkitName", nullptr, "s", [](t_question& q) { q.answer("CelosUI"); } },
    { "Application", "ToolkitVersion", nullptr, "s", [](t_question& q) { q.answer("1.0"); } },
    { "Application", "Version", nullptr, "s", [](t_question& q) { q.answer("1.0"); } },
    { "Application", "AtspiVersion", nullptr, "s", [](t_question& q) { q.answer("2.1"); } },
    { "Application", "Id", nullptr, "i", [](t_question& q) { q.answer(app_id); } },
    { "Application", "GetLocale", "u", "s", [](t_question& q) { q.answer(language); } },

    { "Component", "Contains", "iiu", "b", [](t_question& q) { q.answer(q.node->rect.contains(place_asked(q))); } },
    { "Component", "GetAccessibleAtPoint", "iiu", "(so)", [](t_question& q) {
        const t_vec2 pos = place_asked(q);
        const t_node* const found = q.tree->at(pos);
        q.answer_node(found ? (int)(found - q.tree->nodes.data()) : q.node->rect.contains(pos) ? (int)(q.node - q.tree->nodes.data()) : -1);
    } },
    { "Component", "GetExtents", "u", "(iiii)", [](t_question& q) {
        q.out.align(8);
        answer_rect(q, q.node->rect, q.in.number<uint32_t>());
    } },
    { "Component", "GetPosition", "u", "ii", [](t_question& q) {
        const t_vec2 pos = q.node->rect.min - corner_of(q, q.in.number<uint32_t>());
        q.answer((int)pos.x);
        q.answer((int)pos.y);
    } },
    { "Component", "GetSize", "", "ii", [](t_question& q) {
        q.answer((int)q.node->rect.width());
        q.answer((int)q.node->rect.height());
    } },
    { "Component", "GetLayer", "", "u", [](t_question& q) { q.answer(q.node->role == e_role::window ? 7u : q.node->floating || q.node->level > 0 ? 5u : 3u); } }, // a window, a popup, a widget
    { "Component", "GetMDIZOrder", "", "n", [](t_question& q) { q.out.number((int16_t)-1); } },
    { "Component", "GetAlpha", "", "d", [](t_question& q) { q.answer(1.0); } },
    { "Component", "GrabFocus", "", "b", [](t_question& q) { q.answer(is(*q.node, accessibility::state_focusable) && q.perform({ .what = accessibility::e_action::focus })); } },
    { "Component", "ScrollTo", "u", "b", [](t_question& q) { q.answer(q.node->parent >= 0 && q.perform({ .what = accessibility::e_action::show })); } },
    { "Component", "ScrollToPoint", "uii", "b", [](t_question& q) { q.answer(q.node->parent >= 0 && q.perform({ .what = accessibility::e_action::show })); } },
    { "Component", "SetPosition", "iiu", "b", [](t_question& q) { q.answer(false); } },
    { "Component", "SetSize", "ii", "b", [](t_question& q) { q.answer(false); } },

    { "Action", "NActions", nullptr, "i", [](t_question& q) { q.answer(1); } },
    { "Action", "GetName", "i", "s", [](t_question& q) { q.answer(q.number() == 0 ? action_of(*q.node) : ""); } },
    { "Action", "GetLocalizedName", "i", "s", [](t_question& q) { q.answer(q.number() == 0 ? action_of(*q.node) : ""); } },
    { "Action", "GetDescription", "i", "s", [](t_question& q) { q.answer(""); } },
    { "Action", "GetKeyBinding", "i", "s", [](t_question& q) { q.answer(""); } },
    { "Action", "GetActions", "", "a(sss)", [](t_question& q) {
        const t_writer::t_array all = q.out.begin_array(8);
        q.out.align(8);
        q.answer(action_of(*q.node));
        q.answer("");
        q.answer("");
        q.out.end_array(all);
    } },
    { "Action", "DoAction", "i", "b", [](t_question& q) {
        using accessibility::e_action;
        const bool opens = is(*q.node, accessibility::state_opens) && !accessibility::can_toggle(*q.node) && !accessibility::can_press(*q.node);
        q.answer(q.number() == 0 && q.perform({ .what = !opens ? e_action::press : is(*q.node, accessibility::state_open) ? e_action::close : e_action::open }));
    } },

    { "Value", "MinimumValue", nullptr, "d", [](t_question& q) { q.answer((double)q.node->min); } },
    { "Value", "MaximumValue", nullptr, "d", [](t_question& q) { q.answer((double)q.node->max); } },
    { "Value", "MinimumIncrement", nullptr, "d", [](t_question& q) { q.answer((double)q.node->step); } },
    { "Value", "CurrentValue", nullptr, "d", [](t_question& q) { q.answer((double)q.node->amount); } },
    { "Value", "Text", nullptr, "s", [](t_question& q) { q.answer(q.node->value); } },

    { "Text", "CharacterCount", nullptr, "i", [](t_question& q) { q.answer(letters_of(q.node->value, (int)q.node->value.size())); } },
    { "Text", "CaretOffset", nullptr, "i", [](t_question& q) { q.answer(cursor_of(*q.node)); } },
    { "Text", "GetText", "ii", "s", [](t_question& q) {
        const std::string& text = q.node->value;
        const int from = bytes_of(text, q.number()), to = q.number(), end = to < 0 ? (int)text.size() : bytes_of(text, to);
        q.answer(std::string_view(text).substr((size_t)from, (size_t)larger(end - from, 0)));
    } },
    { "Text", "GetStringAtOffset", "iu", "sii", answer_text<0> },
    { "Text", "GetTextAtOffset", "iu", "sii", [](t_question& q) {
        const int at = bytes_of(q.node->value, q.number());
        answer_part(q, part_at(q.node->value, at, size_of_boundary(q.in.number<uint32_t>())));
    } },
    { "Text", "GetTextBeforeOffset", "iu", "sii", answer_text<-1> },
    { "Text", "GetTextAfterOffset", "iu", "sii", answer_text<1> },
    { "Text", "GetCharacterAtOffset", "i", "i", [](t_question& q) {
        const std::string& text = q.node->value;
        const int at = bytes_of(text, q.number());
        unsigned int c = 0;
        if (at < (int)text.size())
            read_character(&c, text.data() + at, text.data() + text.size());
        q.answer((int)c);
    } },
    { "Text", "SetCaretOffset", "i", "b", [](t_question& q) {
        const int at = q.number();
        q.answer(select(q, at, at));
    } },
    { "Text", "GetNSelections", "", "i", [](t_question& q) { q.answer(q.node->cursor >= 0 && q.node->cursor != q.node->anchor ? 1 : 0); } },
    { "Text", "GetSelection", "i", "ii", [](t_question& q) {
        const bool there = q.number() == 0 && q.node->cursor >= 0;
        q.answer(there ? letters_of(q.node->value, smaller(q.node->cursor, q.node->anchor)) : 0);
        q.answer(there ? letters_of(q.node->value, larger(q.node->cursor, q.node->anchor)) : 0);
    } },
    { "Text", "SetSelection", "iii", "b", [](t_question& q) {
        const bool first = q.number() == 0;
        const int from = q.number(), to = q.number();
        q.answer(first && select(q, from, to));
    } },
    { "Text", "AddSelection", "ii", "b", [](t_question& q) { // there's one at most
        const int from = q.number(), to = q.number();
        q.answer(select(q, from, to));
    } },
    { "Text", "RemoveSelection", "i", "b", [](t_question& q) { q.answer(q.number() == 0 && q.node->cursor >= 0 && select(q, cursor_of(*q.node), cursor_of(*q.node))); } },
    { "Text", "GetAttributes", "i", "a{ss}ii", [](t_question& q) { answer_no_looks(q, true); } },
    { "Text", "GetAttributeRun", "ib", "a{ss}ii", [](t_question& q) { answer_no_looks(q, true); } },
    { "Text", "GetDefaultAttributes", "", "a{ss}", [](t_question& q) { answer_no_looks(q, false); } },
    { "Text", "GetDefaultAttributeSet", "", "a{ss}", [](t_question& q) { answer_no_looks(q, false); } },
    { "Text", "GetAttributeValue", "is", "s", [](t_question& q) { q.answer(""); } },
    { "Text", "GetCharacterExtents", "iu", "iiii", [](t_question& q) {
        const int at = q.number();
        answer_letter_rect(q, at, q.in.number<uint32_t>());
    } },
    { "Text", "GetRangeExtents", "iiu", "iiii", [](t_question& q) {
        const int from = q.number(), to = q.number();
        answer_letter_rect(q, (int64_t)to - from <= 1 ? from : -1, q.in.number<uint32_t>());
    } },
    { "Text", "GetBoundedRanges", "iiiiuuu", "a(iisv)", [](t_question& q) { q.out.end_array(q.out.begin_array(8)); } },
    { "Text", "GetOffsetAtPoint", "iiu", "i", [](t_question& q) { q.answer(-1); } },
    { "Text", "ScrollSubstringTo", "iiu", "b", [](t_question& q) { q.answer(q.perform({ .what = accessibility::e_action::show })); } },
    { "Text", "ScrollSubstringToPoint", "iiuii", "b", [](t_question& q) { q.answer(q.perform({ .what = accessibility::e_action::show })); } },

    { "EditableText", "SetTextContents", "s", "b", [](t_question& q) { q.answer(q.perform({ .what = accessibility::e_action::set_text, .text = std::string(q.in.text()) })); } },
    { "EditableText", "InsertText", "isi", "b", [](t_question& q) {
        const int at = q.number();
        std::string_view text = q.in.text();
        if (const int length = q.number(); length >= 0)
            text = text.substr(0, (size_t)length);
        q.answer(replace(q, at, at, text));
    } },
    { "EditableText", "DeleteText", "ii", "b", [](t_question& q) {
        const int from = q.number(), to = q.number();
        q.answer(replace(q, from, to, ""));
    } },

    { "Selection", "NSelectedChildren", nullptr, "i", [](t_question& q) { q.answer((int)picked_in(q).size()); } },
    { "Selection", "GetSelectedChild", "i", "(so)", [](t_question& q) {
        const std::vector<int> picked = picked_in(q);
        const int index = q.number();
        q.answer_node(index >= 0 && index < (int)picked.size() ? picked[index] : -1);
    } },
    { "Selection", "IsChildSelected", "i", "b", [](t_question& q) {
        const int i = child_at(q, q.number());
        q.answer(i >= 0 && is(q.tree->nodes[i], accessibility::state_picked));
    } },
    { "Selection", "SelectChild", "i", "b", [](t_question& q) {
        const int i = child_at(q, q.number());
        if (i >= 0)
            q.node = &q.tree->nodes[i];
        q.answer(i >= 0 && q.perform({ .what = accessibility::e_action::press }));
    } },
    { "Selection", "SelectAll", "", "b", [](t_question& q) { q.answer(false); } },
    { "Selection", "ClearSelection", "", "b", [](t_question& q) { q.answer(false); } },
    { "Selection", "DeselectChild", "i", "b", [](t_question& q) { q.answer(false); } },
    { "Selection", "DeselectSelectedChild", "i", "b", [](t_question& q) { q.answer(false); } },

    { "Table", "NRows", nullptr, "i", [](t_question& q) { q.answer(q.node->count); } },
    { "Table", "NColumns", nullptr, "i", [](t_question& q) { q.answer(accessibility::columns_of(*q.tree, *q.node)); } },
    { "Table", "Caption", nullptr, "(so)", [](t_question& q) { q.answer_node(-1); } },
    { "Table", "Summary", nullptr, "(so)", [](t_question& q) { q.answer_node(-1); } },
    { "Table", "NSelectedRows", nullptr, "i", [](t_question& q) { q.answer((int)picked_in(q).size()); } }, // of the ones that show
    { "Table", "NSelectedColumns", nullptr, "i", [](t_question& q) { q.answer(0); } },
    { "Table", "GetAccessibleAt", "ii", "(so)", [](t_question& q) {
        const int row = q.number(), column = q.number();
        q.answer_node(accessibility::cell_of(*q.tree, *q.node, row, column));
    } },
    { "Table", "GetIndexAt", "ii", "i", [](t_question& q) {
        const int row = q.number(), column = q.number();
        q.answer(cell_number(q, row, column));
    } },
    { "Table", "GetRowAtIndex", "i", "i", [](t_question& q) { q.answer(place_of_cell(q, q.number()).first); } },
    { "Table", "GetColumnAtIndex", "i", "i", [](t_question& q) { q.answer(place_of_cell(q, q.number()).second); } },
    { "Table", "GetRowDescription", "i", "s", [](t_question& q) {
        const t_node* const row = accessibility::row_of(*q.tree, *q.node, q.number());
        q.answer(row ? row->name : "");
    } },
    { "Table", "GetColumnDescription", "i", "s", [](t_question& q) {
        const t_node* const column = accessibility::column_of(*q.tree, *q.node, q.number());
        q.answer(column ? column->name : "");
    } },
    { "Table", "GetRowExtentAt", "ii", "i", [](t_question& q) { q.answer(1); } },
    { "Table", "GetColumnExtentAt", "ii", "i", [](t_question& q) { q.answer(1); } },
    { "Table", "GetRowHeader", "i", "(so)", [](t_question& q) { q.answer_node(-1); } },
    { "Table", "GetColumnHeader", "i", "(so)", [](t_question& q) { q.answer_node(accessibility::column_of(*q.tree, *q.node, q.number())); } },
    { "Table", "GetSelectedRows", "", "ai", [](t_question& q) {
        const t_writer::t_array all = q.out.begin_array(4);
        for (const int i : picked_in(q))
            q.answer(q.tree->nodes[i].position - 1);
        q.out.end_array(all);
    } },
    { "Table", "GetSelectedColumns", "", "ai", [](t_question& q) { q.out.end_array(q.out.begin_array(4)); } },
    { "Table", "IsRowSelected", "i", "b", [](t_question& q) { q.answer(is_row_picked(q, q.number())); } },
    { "Table", "IsColumnSelected", "i", "b", [](t_question& q) { q.answer(false); } },
    { "Table", "IsSelected", "ii", "b", [](t_question& q) { q.answer(is_row_picked(q, q.number())); } },
    { "Table", "AddRowSelection", "i", "b", [](t_question& q) { q.answer(pick_row(q, q.number(), true)); } },
    { "Table", "RemoveRowSelection", "i", "b", [](t_question& q) { q.answer(pick_row(q, q.number(), false)); } },
    { "Table", "AddColumnSelection", "i", "b", [](t_question& q) { q.answer(false); } },
    { "Table", "RemoveColumnSelection", "i", "b", [](t_question& q) { q.answer(false); } },
    { "Table", "GetRowColumnExtentsAtIndex", "i", "biiiib", [](t_question& q) {
        const auto [row, column] = place_of_cell(q, q.number());
        q.answer(row >= 0);
        for (const int value : { row, column, 1, 1 })
            q.answer(value);
        q.answer(is_row_picked(q, row));
    } },

    { "TableCell", "ColumnSpan", nullptr, "i", [](t_question& q) { q.answer(1); } },
    { "TableCell", "RowSpan", nullptr, "i", [](t_question& q) { q.answer(1); } },
    { "TableCell", "Position", nullptr, "(ii)", [](t_question& q) {
        const accessibility::t_in_table place = accessibility::in_table(*q.tree, *q.node);
        q.out.align(8);
        q.answer(place.at_row);
        q.answer(place.at_column);
    } },
    { "TableCell", "Table", nullptr, "(so)", [](t_question& q) { q.answer_node(accessibility::in_table(*q.tree, *q.node).table); } },
    { "TableCell", "GetRowColumnSpan", "", "biiii", [](t_question& q) {
        q.answer(true);
        answer_place(q);
    } },
    { "TableCell", "GetColumnHeaderCells", "", "a(so)", [](t_question& q) {
        const t_writer::t_array all = q.out.begin_array(8);
        if (const t_node* const column = accessibility::in_table(*q.tree, *q.node).column)
            q.answer_node(column);
        q.out.end_array(all);
    } },
    { "TableCell", "GetRowHeaderCells", "", "a(so)", [](t_question& q) { q.out.end_array(q.out.begin_array(8)); } },
};

// a call, and what it gets

static const t_known_question* find_question(const t_node* node, std::string_view interface, std::string_view member, bool property) {
    if (!interface.starts_with(family))
        return nullptr;
    interface.remove_prefix(family.size());
    const auto name = std::find_if(std::begin(interface_names), std::end(interface_names), [&](const t_name& n) { return interface == n.name; });
    if (name == std::end(interface_names) || !(interfaces_of(node) & (unsigned int)name->number))
        return nullptr;
    const auto found = std::find_if(std::begin(questions), std::end(questions), [&](const t_known_question& q) { return interface == q.interface && member == q.member && property == !q.takes; });
    return found == std::end(questions) ? nullptr : found;
}

static bool look_up(t_question& q, std::string_view path) { // what it's about, false when that isn't there anymore
    if (path == root_path)
        return true;
    int window = 0;
    t_id id = 0;
    if (!path.starts_with(path_begin))
        return false;
    const char* const end = path.data() + path.size();
    const auto [slash, wrong] = std::from_chars(path.data() + path_begin.size(), end, window);
    if (wrong != std::errc() || slash == end || std::from_chars(slash + 1, end, id).ec != std::errc())
        return false;
    for (const t_window& w : open_windows)
        if (w.number == window) {
            q.window = &w;
            q.tree = &w.description->tree();
            q.node = q.tree->find(id);
        }
    return q.node != nullptr;
}

static void write_item(t_question& q) { // all that's worth remembering about it: itself, the app, what it's in and where, how many are in it, its interfaces, name, role, description and states
    q.out.align(8);
    write_object(q.out, q.node ? path_of(q.window->number, q.node->id) : root_path);
    write_object(q.out, root_path);
    write_parent(q);
    q.answer(index_in_parent(q));
    q.answer(q.node ? count_in(*q.tree, *q.node) : (int)open_windows.size());
    write_interfaces(q);
    q.answer(q.node ? q.node->name : program_invocation_short_name);
    q.answer((uint32_t)role_of(q.node).number);
    q.answer(help_of(q.node));
    write_states(q);
}

static void set_property(t_question& q) { // the two that can be
    const std::string_view interface = q.in.text(), name = q.in.text(), type = q.in.signature();
    if (!q.node && name == "Id" && type == "i")
        app_id = q.number();
    else if (q.node && q.node->role != e_role::progress && find_question(q.node, interface, name, true) && name == "CurrentValue" && type == "d")
        if (const double value = q.in.number<double>(); value == value) // as far as it goes
            q.perform({ .what = accessibility::e_action::set_number, .number = clamp(value, (double)q.node->min, (double)q.node->max) });
}

static const char* answer(t_question& q, const t_message& message, std::string& kind) { // what's wrong with it. kind: of what's in the answer
    if (message.path == cache_path) { // everything at once, for a start. what changes is told
        if (message.member != "GetItems")
            return "UnknownMethod";
        kind = "a((so)(so)(so)iiassusau)";
        const t_writer::t_array all = q.out.begin_array(8);
        write_item(q);
        for (const t_window& window : open_windows) {
            q.window = &window;
            q.tree = &window.description->tree();
            for (int i = 0; i < q.tree->count; i++) {
                q.node = &q.tree->nodes[i];
                if (!is(*q.node, accessibility::state_repeats))
                    write_item(q);
            }
        }
        q.out.end_array(all);
        return nullptr;
    }
    const bool there = look_up(q, message.path);
    if (message.member == "Set" || message.member == "SetExtents") { // an error would end orca: its library doesn't expect one for these
        if (message.member == "Set" && there)
            set_property(q);
        else if (message.member == "SetExtents") {
            kind = "b";
            q.answer(false);
        }
        return nullptr;
    }
    if (!there)
        return "UnknownObject";

    if (message.interface == "org.freedesktop.DBus.Properties") {
        const std::string_view interface = q.in.text(), name = message.member == "Get" ? q.in.text() : "";
        if (message.member == "Get") {
            const t_known_question* const known = find_question(q.node, interface, name, true);
            if (!known)
                return "UnknownProperty";
            kind = "v";
            q.out.signature(known->gives);
            known->answer(q);
            return nullptr;
        }
        if (message.member != "GetAll")
            return "UnknownMethod";
        kind = "a{sv}";
        const t_writer::t_array all = q.out.begin_array(8);
        for (const t_known_question& known : questions)
            if (!known.takes && find_question(q.node, interface, known.member, true) == &known) {
                q.out.align(8);
                q.answer(known.member);
                q.out.signature(known.gives);
                known.answer(q);
            }
        q.out.end_array(all);
        return nullptr;
    }

    const t_known_question* const known = find_question(q.node, message.interface, message.member, false);
    if (!known)
        return "UnknownMethod";
    if (message.signature != known->takes)
        return "InvalidArgs";
    kind = known->gives;
    known->answer(q);
    return nullptr;
}

static void follow_interest() { // describes the windows as long as somebody wants to know
    const bool now = listened || !asking.empty();
    {
        const std::lock_guard lock(accessibility::tree_mutex);
        if (now == wanted)
            return;
        wanted = now;
        open_windows.clear();
    }
    known.clear();
    since = clock_type::now();
    accessibility::system_asks(now);
}

static void take_call(const t_message& message) {
    if (message.sender != registry && asking.insert(message.sender).second) {
        readers.watch_name(message.sender);
        follow_interest();
    }
    t_question q = { .in = { .bytes = message.body } };
    std::string kind;
    const char* wrong;
    {
        std::unique_lock lock(accessibility::tree_mutex);
        if (wanted) // they are there a frame later
            described.wait_until(lock, since + std::chrono::milliseconds(300), [] { return (int)open_windows.size() >= app_windows; });
        wrong = answer(q, message, kind);
        if (!wrong && q.in.broken)
            wrong = "InvalidArgs";
    }
    if (!message.wants_answer)
        return;
    t_message out = answer_to(message, wrong);
    if (!wrong) {
        out.signature = std::move(kind);
        out.body = std::move(q.out.bytes);
    }
    readers.send(std::move(out));
}

static const char* const registry_name = "org.a11y.atspi.Registry"; // it knows all apps, and who wants to hear from them

static void ask_listeners() { listeners_asked = readers.send(call_to(registry_name, "/org/a11y/atspi/registry", registry_name, "GetRegisteredEvents")); }

static void take(t_message& message) { // on the readers' connection's thread, like all that follows
    if (message.type == t_message::call)
        return take_call(message);
    if (message.type == t_message::gone) {
        lost = true;
        return platform::wake();
    }
    if (message.type == t_message::signal && message.member == "NameOwnerChanged") { // it's gone
        t_reader in = { .bytes = message.body };
        asking.erase(std::string(in.text()));
        follow_interest();
    }
    else if (message.type == t_message::signal && message.member == "EventListenerRegistered") {
        listened = true;
        follow_interest();
    }
    else if (message.type == t_message::signal && message.member == "EventListenerDeregistered")
        ask_listeners();
    else if (message.type == t_message::answer && message.answers == listeners_asked) {
        t_reader in = { .bytes = message.body };
        listened = in.array(8) > in.at && !in.broken;
        registry = message.sender;
        if (!std::exchange(embedded, true)) { // now that the app's own name is known it's one of the desktop's
            t_writer values;
            write_object(values, root_path);
            readers.send(call_to(registry_name, root_path, "org.a11y.atspi.Socket", "Embed", "(so)", values));
        }
        follow_interest();
    }
}

// what changed since the last time they were told

template<class F> static void tell(const std::string& path, const char* about, const char* what, std::string_view detail, int first, int second, const char* type, const F& write) {
    t_writer values;
    values.text(detail);
    values.number((int32_t)first);
    values.number((int32_t)second);
    values.signature(type);
    write(values);
    values.end_array(values.begin_array(8));
    t_message message;
    message.type = t_message::signal;
    message.path = path;
    message.interface = std::string(family) + "Event." + about;
    message.member = what;
    message.signature = "siiva{sv}";
    message.body = std::move(values.bytes);
    readers.send(std::move(message));
}
static void tell_text(const std::string& path, const char* about, const char* what, std::string_view detail, int first, int second, std::string_view text) {
    tell(path, about, what, detail, first, second, "s", [&](t_writer& out) { out.text(text); });
}
static void tell_object(const std::string& path, const char* what, std::string_view detail, int index, const std::string& object) {
    tell(path, "Object", what, detail, index, 0, "(so)", [&](t_writer& out) { write_object(out, object); });
}
static void tell_state(const std::string& path, std::string_view state, bool on) {
    tell(path, "Object", "StateChanged", state, on, 0, "i", [](t_writer& out) { out.number((int32_t)0); });
}

static void tell_places(int window, const t_tree& before, const t_tree& now) { // what came, went or is in another place. only what it's in is told, not all that's in there
    static std::vector<unsigned char> stays; // of now
    static std::vector<int> last;            // the last one that does, of before, for everything that something is in
    stays.assign((size_t)now.count, 0);
    last.assign((size_t)now.count, -1);
    const auto was_in = [&](const t_node& node) { return node.parent >= 0 ? before.nodes[node.parent].id : 0; };
    for (int i = 1; i < now.count; i++) {
        const t_node& node = now.nodes[i];
        const t_node* const old = is(node, accessibility::state_repeats) ? nullptr : before.find(node.id);
        if (!old || is(*old, accessibility::state_repeats) || was_in(*old) != now.nodes[node.parent].id)
            continue;
        const int place = (int)(old - before.nodes.data());
        if (place > last[node.parent]) {
            last[node.parent] = place;
            stays[i] = 1;
        }
    }
    for (int i = 1; i < before.count; i++) {
        const t_node& old = before.nodes[i];
        if (is(old, accessibility::state_repeats))
            continue;
        const t_node* const node = now.find(old.id);
        if (node && stays[node - now.nodes.data()])
            continue;
        if (now.find(was_in(old)))
            tell_object(path_of(window, was_in(old)), "ChildrenChanged", "remove", index_of(before, old), path_of(window, old.id));
        if (!node) { // they may forget it
            t_message gone;
            t_writer values;
            write_object(values, path_of(window, old.id));
            gone.type = t_message::signal;
            gone.path = cache_path;
            gone.interface = std::string(family) + "Cache";
            gone.member = "RemoveAccessible";
            gone.signature = "(so)";
            gone.body = std::move(values.bytes);
            readers.send(std::move(gone));
        }
    }
    for (int i = 1; i < now.count; i++) {
        const t_node& node = now.nodes[i];
        if (!stays[i] && !is(node, accessibility::state_repeats) && before.find(now.nodes[node.parent].id))
            tell_object(path_of(window, now.nodes[node.parent].id), "ChildrenChanged", "add", index_of(now, node), path_of(window, node.id));
    }
}

static void tell_typed(const std::string& path, const std::string& before, const std::string& now) { // the part that isn't the same
    size_t begin = 0, end = 0;
    const size_t shorter = std::min(before.size(), now.size());
    while (begin < shorter && before[begin] == now[begin])
        begin++;
    while (begin > 0 && (((unsigned char)before[begin] & 0xC0) == 0x80 || ((unsigned char)now[begin] & 0xC0) == 0x80)) // back to where its letter starts
        begin--;
    while (end < shorter - begin && before[before.size() - 1 - end] == now[now.size() - 1 - end])
        end++;
    while (end > 0 && ((unsigned char)now[now.size() - end] & 0xC0) == 0x80)
        end--;
    const int at = letters_of(now, (int)begin);
    for (const auto& [text, what] : { std::pair(&before, "delete"), std::pair(&now, "insert") })
        if (const std::string_view part = std::string_view(*text).substr(begin, text->size() - end - begin); !part.empty())
            tell_text(path, "Object", "TextChanged", what, at, letters_of(part, (int)part.size()), part);
}

static void tell_changes(int window, const t_node& old, bool was_active, const t_node& node, bool active, bool just_read) {
    const std::string path = path_of(window, node.id);
    if (node.name != old.name)
        tell_text(path, "Object", "PropertyChange", "accessible-name", 0, 0, node.name);
    if (help_of(&node) != help_of(&old))
        tell_text(path, "Object", "PropertyChange", "accessible-description", 0, 0, help_of(&node));
    if (role_of(&node).number != role_of(&old).number)
        tell(path, "Object", "PropertyChange", "accessible-role", 0, 0, "u", [&](t_writer& out) { out.number((uint32_t)role_of(&node).number); });
    if (accessibility::has_range(node) && node.amount != old.amount)
        tell(path, "Object", "PropertyChange", "accessible-value", 0, 0, "d", [&](t_writer& out) { out.number((double)node.amount); });
    const uint64_t states = states_of(node, active), changed = states ^ states_of(old, was_active);
    if (changed)
        for (const t_name& state : state_names)
            if (changed >> state.number & 1)
                tell_state(path, state.name, states >> state.number & 1);
    if (accessibility::has_text(node)) {
        if (node.value != old.value && !just_read)
            tell_typed(path, old.value, node.value);
        if (node.cursor >= 0 && node.cursor != old.cursor)
            tell(path, "Object", "TextCaretMoved", "", cursor_of(node), 0, "i", [](t_writer& out) { out.number((int32_t)0); });
        const auto selected = [](const t_node& n) { return n.cursor < 0 || n.cursor == n.anchor ? std::pair(0, 0) : std::pair(smaller(n.cursor, n.anchor), larger(n.cursor, n.anchor)); };
        if (node.cursor >= 0 && selected(node) != selected(old)) // once the keyboard is gone nothing is, but that isn't said
            tell(path, "Object", "TextSelectionChanged", "", 0, 0, "i", [](t_writer& out) { out.number((int32_t)0); });
    }
}

static void tell_what_is_new(int window, t_known& told, bool active) { // tree is how it was, next how it is
    const t_tree& before = told.tree, & now = told.next;
    const std::string whole = path_of(window, window_id);
    const t_node* const focused = active ? now.focused() : nullptr;
    const t_id focus = focused ? focused->id : 0;
    // where the keyboard is comes first. what's said about something that has it already is news about that to orca, and when
    // what had it is gone it looks for it itself. only what's new has to be known before the keyboard can be on it
    const t_node* const known_already = before.find(focus);
    // a list under a text box doesn't get the keyboard, its picked row is told as that. orca is there with its thoughts then, so
    // it's told to come back when the list closes, unless that's because something was typed: it comes back with that
    const t_node* const row = active ? accessibility::suggested(now) : nullptr, * const old_row = accessibility::suggested(before);
    const bool comes_back = known_already && focus && told.focus == focus && old_row && !row && (focused->value == known_already->value || focused->value == old_row->name);
    const bool read = comes_back || (focus && told.focus != focus); // what has the keyboard now, with what's in it
    if (before.count > 0 && !known_already)
        tell_places(window, before, now);
    if (told.focus && told.focus != focus && now.find(told.focus))
        tell_state(path_of(window, told.focus), "focused", false);
    if (told.active != active)
        tell_text(whole, "Window", active ? "Activate" : "Deactivate", "", 0, 0, now.nodes[0].name);
    if (read)
        tell_state(path_of(window, focus), "focused", true);
    if (known_already)
        tell_places(window, before, now);
    const t_id suggestions = row ? now.nodes[row->parent].id : 0;
    t_id picked_from = suggestions;
    for (int i = 0; i < now.count; i++) {
        const t_node& node = now.nodes[i];
        const t_node* const old = before.find(node.id);
        if (!old || is(node, accessibility::state_repeats))
            continue;
        tell_changes(window, *old, told.active, node, active, read && node.id == focus);
        if (is(node, accessibility::state_picked) != is(*old, accessibility::state_picked) && node.parent >= 0 && now.nodes[node.parent].id != picked_from && (interfaces_of(&now.nodes[node.parent]) & of_selection)) {
            picked_from = now.nodes[node.parent].id;
            tell(path_of(window, picked_from), "Object", "SelectionChanged", "", 0, 0, "i", [](t_writer& out) { out.number((int32_t)0); });
        }
    }
    if (row && (!old_row || old_row->id != row->id || old_row->name != row->name))
        tell(path_of(window, suggestions), "Object", "SelectionChanged", "", 0, 0, "i", [](t_writer& out) { out.number((int32_t)0); });
    told.active = active;
    told.focus = focus;
    std::swap(told.tree, told.next);
}

static void copy(const t_tree& from, t_tree& to) { // into the memory it has
    if ((int)to.nodes.size() < from.count)
        to.nodes.resize((size_t)from.count);
    std::copy_n(from.nodes.begin(), from.count, to.nodes.begin());
    to.count = from.count;
    to.ids = from.ids;
}

static int rest() { // tells what's new. what the keyboard is on right away, and the rest a few times a second, or a meter that moves all the time would leave them no time for anything else
    constexpr auto pause = std::chrono::milliseconds(200);
    if (!listeners_asked) { // it's the first time
        readers.watch(std::string("interface='") + registry_name + "'");
        ask_listeners();
    }
    if (!embedded)
        return -1;
    const clock_type::time_point now = clock_type::now();
    int longest = -1;
    static std::vector<std::pair<int, bool>> due; // the windows', and whether they have the keyboard
    due.clear();
    static std::vector<int> there;
    there.clear();
    {
        const std::lock_guard lock(accessibility::tree_mutex);
        for (const t_window& window : open_windows) {
            there.push_back(window.number);
            t_known& told = known[window.number];
            if (told.frame == window.frame)
                continue;
            const t_tree& tree = window.description->tree();
            const t_node* const focused = window.active ? tree.focused() : nullptr, * const last = focused ? told.tree.find(focused->id) : nullptr;
            const bool hurry = window.active != told.active || (focused ? focused->id : 0) != told.focus
                || (focused && (!last || last->state != focused->state || last->cursor != focused->cursor || last->anchor != focused->anchor || last->amount != focused->amount || last->value != focused->value || last->name != focused->name));
            if (!hurry && now - told.when < pause) {
                const int left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(told.when + pause - now).count() + 1;
                longest = longest < 0 ? left : std::min(longest, left);
                continue;
            }
            told.frame = window.frame;
            told.when = now;
            copy(tree, told.next);
            due.push_back({ window.number, window.active });
        }
    }
    for (auto at = known.begin(); at != known.end(); )
        if (const int number = at->first; std::find(there.begin(), there.end(), number) == there.end()) {
            tell_text(path_of(number, window_id), "Window", "Destroy", "", 0, 0, at->second.tree.count > 0 ? at->second.tree.nodes[0].name : "");
            tell_object(root_path, "ChildrenChanged", "remove", 0, path_of(number, window_id));
            at = known.erase(at);
        }
        else
            ++at;
    for (const auto& [number, active] : due) {
        t_known& told = known[number];
        if (told.tree.count == 0) {
            tell_object(root_path, "ChildrenChanged", "add", (int)(std::find(there.begin(), there.end(), number) - there.begin()), path_of(number, window_id));
            tell_text(path_of(number, window_id), "Window", "Create", "", 0, 0, told.next.nodes[0].name);
        }
        tell_what_is_new(number, told, active);
    }
    return longest;
}

// the ui's side

static void leave() { // the readers
    readers.close();
    {
        const std::lock_guard lock(accessibility::tree_mutex);
        wanted = false;
        open_windows.clear();
    }
    if (listened || !asking.empty())
        accessibility::system_asks(false);
    known.clear();
    asking.clear();
    listened = embedded = lost = false;
    listeners_asked = 0;
    registry.clear();
}

void celosia_glfw::atspi::follow(int windows) {
    if (windows != app_windows) {
        const std::lock_guard lock(accessibility::tree_mutex);
        app_windows = windows;
    }
    std::string address;
    if (!desktop::readers_moved(&address) && !lost)
        return;
    leave();
    if (address.empty())
        return;
    const char* const messages = setlocale(LC_MESSAGES, nullptr);
    language = messages ? messages : "";
    readers.open(address, take, rest);
}

static t_window* window_of(GLFWwindow* handle) { // null while it isn't described
    const auto at = std::find_if(open_windows.begin(), open_windows.end(), [handle](const t_window& window) { return window.handle == handle; });
    return at == open_windows.end() ? nullptr : &*at;
}

void celosia_glfw::atspi::describe(GLFWwindow* handle) {
    {
        const std::lock_guard lock(accessibility::tree_mutex);
        if (!wanted)
            return;
        t_window* window = window_of(handle);
        if (!window)
            window = &open_windows.emplace_back(t_window{ handle, ++opened, accessibility::description() });
        accessibility::t_description& all = *window->description;
        all.trees[all.current].nodes[0].name = glfwGetWindowTitle(handle); // as it's called everywhere else
        window->pos = platform::window_rect().min;
        window->active = input::focused();
        window->frame++;
    }
    described.notify_all();
    readers.poke();
}

void celosia_glfw::atspi::typed_at(GLFWwindow* handle, const t_rect* cursor) {
    if (!accessibility::active)
        return;
    const std::lock_guard lock(accessibility::tree_mutex);
    if (t_window* const window = window_of(handle))
        window->cursor = cursor ? *cursor : t_rect();
}

void celosia_glfw::atspi::announce(GLFWwindow* handle, const char* text, bool now) {
    int number = 0;
    {
        const std::lock_guard lock(accessibility::tree_mutex);
        if (const t_window* const window = window_of(handle))
            number = window->number;
    }
    if (number)
        tell_text(path_of(number, window_id), "Object", "Announcement", "", now ? 2 : 1, 0, text); // rude or polite
}

void celosia_glfw::atspi::close_window(GLFWwindow* handle) {
    {
        const std::lock_guard lock(accessibility::tree_mutex);
        std::erase_if(open_windows, [handle](const t_window& window) { return window.handle == handle; });
    }
    readers.poke();
}

void celosia_glfw::atspi::close() { leave(); }
#endif
