#include "inspect.h"
#include "theme_values.h"
#include <algorithm>

// what each thing in the app's window is, pointed at there or picked from all of them: what it's called, what it's in, where in
// the app's code it's made and the values of the theme it's drawn with. it's the tree that a screen reader gets, so what has no
// name here has none there either

using namespace celosia;
using accessibility::t_node, accessibility::t_tree;
namespace themes = style::themes;

namespace {
    class t_widgets final : public tools::t_page {
    public:
        t_widgets() : widgets(std::make_shared<t_widgets*>(this)) {}
        void top() override;
        void draw() override;
        void leave() override;
        void point() override;
    private:
        const std::shared_ptr<t_widgets*> widgets;  // for the app's window, that draws where something is
        std::shared_ptr<accessibility::t_description> window;
        tools::t_theme_values values;
        std::string search;
        std::vector<std::pair<int, int>> rows;      // of the ones in the tree that fit, and how deep they are in it
        std::vector<int> depths;
        bool pointing = false;
        t_id picked = 0, pointed = 0;
        t_id shown = 0;                             // the one whose details showed last
        t_id marked = 0, marks = 0;                 // the one the mouse or the keyboard is on in these rows, and what the app's window draws around
        double since = -FLT_MAX;                    // it was picked, by ui::time. it's marked for a moment
        bool go_to_it = false;                      // in the tree
        t_id was = 0;                               // what the app's window had in its last frame, as a number

        t_id looked_at = 0;                         // by inspect(), with its state, the theme and the shaders it had
        unsigned int state = 0;
        std::string theme;
        const effects::t_shader* shaders[std::size(themes::all_fills)] = {};
        int built = 0;                              // frames of the app's window since then
        bool waits = false;                         // for something to be found out
        tools::t_inspected found;

        const t_tree& tree() const { return window->tree(); }
        void look();
        void pick(t_id id);
        void mark();
        void all();
        void row(const t_node& node, int depth);
        void about(const t_node& node);
        void path(const t_node& node);
        void problems(const t_node& node);
        void facts(const t_node& node);
        void code();
        void drawn_with();
    };
}

static constexpr double marked_for = 1.0;
static constexpr t_rgba mark_color = rgba(255, 0, 255), mark_fill = rgba(255, 0, 255, 30);

static std::string kind_of(const t_node& node) { // "button"
    const std::string_view kind = tools::kind_of(node.role);
    return std::string(kind.substr(kind.find(' ') + 1));
}

static std::string name_of(const t_node& node) { // on one line
    std::string out = node.name.empty() ? kind_of(node) : node.name;
    std::replace(out.begin(), out.end(), '\n', ' ');
    return out;
}

static bool can_be_said(const std::string& name) { // more than icons
    for (const char* at = name.c_str(), * const end = at + name.size(); at < end;) {
        unsigned int c;
        at += larger(read_character(&c, at, end), 1);
        if (c > ' ' && (c < 0xE000 || c > 0xF8FF))
            return true;
    }
    return false;
}

static std::string size_text(t_vec2 size) { return tools::number(rounded(size.x), 0) + " \xC3\x97 " + tools::number(rounded(size.y), 0); }

static float text_y(const t_rect& rect) { return whole(rect.center().y - core::font_size() * 0.5f); }

static float width_of(std::string_view text, t_typeface* font = nullptr) { return text.empty() ? 0.f : render::text::size(text.data(), text.data() + text.size(), font).x; }

static bool link(const char* label, const std::string& text, bool* hovered) { // as wide as it is, or as there's room
    const std::string_view fits = render::text::fitting(text, core::room().x);
    const widgets::t_custom w = widgets::custom(label, { .size = { width_of(fits) / style::scale, (core::font_size() + 2.f) / style::scale }, .role = accessibility::e_role::link, .label = false });
    accessibility::name(text.c_str());
    if (w.visible)
        render::text::draw(w.drawlist, t_vec2(w.frame.min.x, text_y(w.frame)), tools::faint().mix(style::tones::accent, w.hovered), fits.data(), fits.data() + fits.size());
    if (*hovered = w.visible && core::over_last(); *hovered)
        ui::cursor = ui::cursor_hand;
    return w.pressed;
}

// in the app's window

void t_widgets::mark() { // core::over
    const core::from_left all(0.f, ui::display_size.x);
    const t_tree& nodes = accessibility::tree();
    built++;
    t_id now = hash("##all");
    for (int i = 0; i < nodes.count; i++) {
        const t_node& node = nodes.nodes[i];
        const struct { t_id id; unsigned int state; t_rect rect; t_id texts; } of_it = { node.id, node.state, node.rect, hash(node.value, hash(node.name)) };
        now = hash_bytes(&of_it, sizeof(of_it), now);
    }
    if (now != was) { // the tools show it too
        was = now;
        const ui::meanwhile there(windows::state(tools::title));
        windows::happened();
    }

    input::t_pointing& mouse = input::pointing;
    const t_node* node = nullptr;
    if (mouse.on && nodes.count > 0) {
        const t_rect inside(t_vec2(0.f, 0.f), ui::display_size);
        node = nodes.at(mouse.pos);
        if (!node && inside.contains(mouse.pos))
            node = &nodes.nodes[0];
        const bool clicked = mouse.clicked && node, ended = clicked || mouse.ended;
        if (const t_id at = node ? node->id : 0; at != pointed || ended) {
            pointed = at;
            if (clicked)
                pick(at);
            if (ended)
                mouse = {}, pointing = false;
            if (clicked)
                tools::open(); // it comes to the front
            const ui::meanwhile there(windows::state(tools::title));
            windows::happened();
        }
        ui::cursor = ui::cursor_hand;
    }
    else {
        const double left = since + marked_for - ui::time;
        node = nodes.find(marks ? marks : left > 0.0 ? picked : 0);
        if (node && !marks)
            ui::animate_in((float)left);
    }
    if (!node || node->state & accessibility::state_hidden)
        return;

    // a line around it, or on it where it's at the window's edge
    t_drawlist* const drawlist = core::drawlist();
    const float line = larger(1.f, rounded(2.f * style::scale)), half = line * 0.5f;
    const auto from = [&](float at) { return larger(at - half, at >= 0.f ? half : -FLT_MAX) - 0.5f; }; // rect() draws its line half a pixel in
    const auto to = [&](float at, float end) { return smaller(at + half, at <= end ? end - half : FLT_MAX) + 0.5f; };
    const t_rect& rect = node->rect;
    drawlist->fill_rect(node->shown.min, node->shown.max, mark_fill);
    drawlist->push_clip(node->shown.min - t_vec2(line, line), node->shown.max + t_vec2(line, line));
    drawlist->rect(t_vec2(from(rect.min.x), from(rect.min.y)), t_vec2(to(rect.max.x, ui::display_size.x), to(rect.max.y, ui::display_size.y)), mark_color, 0.f, line);
    drawlist->pop_clip();

    // what it is, next to it
    const std::string kind = node->name.empty() ? "" : kind_of(*node), size = size_text(rect.size() / style::scale), name(render::text::fitting(name_of(*node), core::font_size() * 20.f));
    const float gap = whole(8.f * style::scale), height = whole(core::font_size() + gap);
    const t_vec2 room(gap * 2.f + width_of(name) + (kind.empty() ? 0.f : gap + width_of(kind)) + gap + width_of(size), height);
    t_vec2 pos(node->shown.min.x, node->shown.min.y - height - line * 2.f);
    if (pos.y < 0.f)
        pos.y = node->shown.max.y + line * 2.f;
    if (pos.y + height > ui::display_size.y) // it's as tall as the window
        pos.y = node->shown.min.y + line * 2.f;
    pos = whole(larger(smaller(pos, ui::display_size - room), t_vec2(0.f, 0.f)));
    const t_rect tag(pos, pos + room);
    drawlist->fill_rect(tag.min, tag.max, rgba(24, 24, 28, 240), 4.f * style::scale);
    float x = pos.x + gap;
    for (const auto& [text, color] : { std::pair(&name, rgba(255, 255, 255)), std::pair(&kind, rgba(255, 150, 255)), std::pair(&size, rgba(180, 180, 190)) })
        if (!text->empty()) {
            render::text::draw(drawlist, t_vec2(x, text_y(tag)), color, text->c_str());
            x += width_of(*text) + gap;
        }
}

// what's looked at

void t_widgets::look() {
    const tools::t_there there;
    if (std::shared_ptr<accessibility::t_description> now = accessibility::description(); now != window) { // another window
        window = std::move(now);
        picked = 0;
    }
    if (!core::over)
        core::over = [from = std::weak_ptr(widgets)] {
            if (const auto page = from.lock())
                (*page)->mark();
        };
    if (!accessibility::watched) { // its next frame says what's there
        accessibility::watched = true;
        windows::happened();
    }
    if (input::pointing.on != pointing) {
        input::pointing = { .on = pointing, .pos = input::mouse_in_window() };
        pointed = 0;
        windows::happened();
    }
    if (marks != marked) {
        marks = marked;
        windows::happened();
    }

    const t_node* const node = picked ? tree().find(picked) : nullptr;
    static constexpr unsigned int counts = accessibility::state_disabled | accessibility::state_on | accessibility::state_picked | accessibility::state_open;
    bool other = false;
    for (int i = 0; i < count(shaders); i++)
        other |= shaders[i] != themes::all_fills[i].used->shader;
    if (const std::string& name = themes::chosen().name; node && (looked_at != picked || (node->state & counts) != state || name != theme || other)) { // it's drawn with other values then
        looked_at = picked;
        state = node->state & counts;
        theme = name;
        for (int i = 0; i < count(shaders); i++)
            shaders[i] = themes::all_fills[i].used->shader;
        built = 0;
        tools::inspect(picked);
    }
    else if (!node && looked_at) {
        looked_at = 0;
        tools::inspect(0);
    }
    const tools::t_inspected& now = tools::inspected();
    waits = node && !(now.looked && now.placed);
    if (now.node != found.node || !waits || !found.looked || !found.placed) // what's known stays until all of it is known again
        found = now;
}

void t_widgets::pick(t_id id) {
    picked = id;
    since = ui::time;
    go_to_it = true;
    windows::happened();
}

void t_widgets::point() {
    pointing = true;
    look();
}

void t_widgets::leave() {
    values.leave();
    const tools::t_there there;
    pointing = false;
    marks = marked = pointed = looked_at = 0;
    since = -FLT_MAX;
    accessibility::watched = false;
    input::pointing = {};
    core::over = nullptr;
    tools::inspect(0);
    found = {};
    windows::happened();
}

// everything in the window

void t_widgets::row(const t_node& node, int depth) {
    const widgets::t_custom w = widgets::custom("##one", { .size = { core::room().x / style::scale, 22.f }, .role = accessibility::e_role::option, .about = { .state = node.id == picked ? accessibility::state_picked : 0u }, .label = false });
    const std::string name = name_of(node), kind = node.name.empty() ? "" : kind_of(node);
    accessibility::name(name.c_str());
    if (core::over_last() || (core::focused(w.id) && input::focused()))
        marked = node.id;
    if (w.pressed) {
        const tools::t_there there;
        pick(node.id);
        accessibility::perform({ accessibility::e_action::show, node.id });
    }
    if (!w.visible)
        return;
    const style::t_tone text = style::tones::text;
    if (node.id == picked)
        w.drawlist->fill_rect(w.frame.min, w.frame.max, style::t_tone(style::tones::accent).alpha(0.3f));
    else if (node.id == pointed || w.hovered > 0.f)
        w.drawlist->fill_rect(w.frame.min, w.frame.max, text.alpha(0.08f * (node.id == pointed ? 1.f : w.hovered)));
    const float side = whole(8.f * style::scale), y = text_y(w.frame), left = w.frame.min.x + side + whole(smaller(depth, 10) * 12.f * style::scale);
    float right = w.frame.max.x - side;
    if (!kind.empty())
        right -= tools::text(t_vec2(right, y), kind, tools::faint(), 1.f).x + side;
    const std::string_view fits = render::text::fitting(name, right - left);
    render::text::draw(w.drawlist, t_vec2(left, y), node.name.empty() || node.state & accessibility::state_hidden ? tools::faint() : text, fits.data(), fits.data() + fits.size());
}

static bool has_word(std::string_view text, std::string_view word) { // in small or large letters
    const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
    return std::search(text.begin(), text.end(), word.begin(), word.end(), [&](char a, char b) { return low(a) == low(b); }) != text.end();
}

void t_widgets::all() {
    const t_tree& nodes = tree();
    const auto look_for = [&] {
        rows.clear();
        depths.clear();
        for (int i = 0; i < nodes.count; i++) {
            const t_node& node = nodes.nodes[i];
            depths.push_back(node.parent < 0 ? 0 : depths[node.parent] + 1);
            bool fits = true;
            for (std::string_view left = search; fits && !left.empty();) {
                const std::string_view word = left.substr(0, left.find(' '));
                left.remove_prefix(smaller(word.size() + 1, left.size()));
                fits = has_word(node.name, word) || has_word(node.value, word) || has_word(tools::kind_of(node.role), word);
            }
            if (fits)
                rows.push_back({ i, search.empty() ? depths[i] : 0 });
        }
    };
    const auto row_of_it = [&] { return (int)(std::find_if(rows.begin(), rows.end(), [&](const auto& one) { return nodes.nodes[one.first].id == picked; }) - rows.begin()); };
    look_for();
    go_to_it &= nodes.find(picked) != nullptr;
    if (go_to_it && row_of_it() == (int)rows.size()) {
        search.clear();
        look_for();
    }

    const style::t_look::t_card& card = style::themes::active.card;
    const t_rect rect(core::cursor(), core::cursor() + t_vec2(core::room().x, whole(larger(ui::size.y * 0.32f, 110.f * style::scale))));
    core::drawlist()->fill_rect(rect.min, rect.max, card.fill, (float)style::general::rounding);
    core::drawlist()->rect(rect.min, rect.max, card.border, (float)style::general::rounding, 1.f);
    scroll_area::begin("##all", rect.size());
    {
        const style::scoped dense(style::general::spacing, t_vec2(style::general::spacing.x, 0.f));
        if (go_to_it) {
            const float height = rounded(22.f * style::scale), y = core::cursor().y + height * (float)row_of_it();
            core::show(core::surface()->id, t_rect(core::cursor().x, y - height, core::cursor().x + 1.f, y + height * 2.f)); // with the ones next to it
            go_to_it = false;
        }
        widgets::list("Everything in the window", (int)rows.size(), [&](int i) { row(nodes.nodes[rows[i].first], rows[i].second); });
        if (rows.empty())
            tools::explain(nodes.count == 0 ? "It comes with the window's next frame" : "There's nothing like that in the window");
    }
    scroll_area::end();
}

void t_widgets::top() {
    look();
    marked = 0;
    values.look();
    const style::scoped aligned(style::layout::align, 0.f);
    layout::row({ layout::fit(), layout::grow() },
        [&] {
            style::t_look::t_button on = style::themes::active.button;
            if (pointing) {
                on.fill.idle = on.fill.hovered = on.border.idle = on.border.hovered = style::tones::accent;
                on.text = style::t_tone(style::tones::background);
            }
            const style::scoped looks_on(style::themes::active.button, on);
            const bool pressed = widgets::button("Point at it");
#ifdef CELOSUI_DEBUG
            if (tools::key == keys::f1 + 11)
                widgets::tooltip("Shift+F12 in the app's window does the same");
#endif
            if (pressed || (pointing && input::key_pressed(keys::escape, false)))
                pointing = !pointing;
        },
        [&] {
            widgets::text_box("##search", &search, { .hint = "Search" });
            accessibility::name("Search");
        });
    all();
}

// the one that's picked

static void fact(const char* name, const std::string& text, const char* more = nullptr) {
    const t_vec2 pos = core::cursor();
    const float left = whole(64.f * style::scale), room = core::room().x;
    const std::string_view fits = render::text::fitting(text, room - left);
    const t_rect rect(pos, pos + t_vec2(room, core::font_size()));
    core::layout(rect.size(), 0.f);
    const bool visible = core::add(rect, 0);
    accessibility::item(accessibility::e_role::text, nullptr);
    accessibility::name((std::string(name) + ": " + text).c_str());
    if (more || fits != text)
        widgets::tooltip(more ? more : text.c_str());
    if (!visible)
        return;
    tools::text(pos, name, tools::faint());
    render::text::draw(core::drawlist(), pos + t_vec2(left, 0.f), style::t_tone(style::tones::text), fits.data(), fits.data() + fits.size());
}

void t_widgets::path(const t_node& node) { // what it's in, the window first
    std::vector<const t_node*> in;
    for (int i = node.parent; i >= 0; i = tree().nodes[i].parent)
        in.insert(in.begin(), &tree().nodes[i]);
    const float left = core::cursor().x, right = left + core::room().x, gap = whole(5.f * style::scale);
    float x = left;
    for (const t_node* const outer : in) {
        const std::string text = ui::right_to_left ? "\xE2\x80\xB9 " + name_of(*outer) : name_of(*outer) + " \xE2\x80\xBA"; // towards what's in it
        const float width = smaller(width_of(text), right - left);
        if (x > left && x + gap + width <= right)
            core::same_line(gap), x += gap + width;
        else
            x = left + width;
        core::push_id((int)outer->id);
        bool hovered;
        if (link("##in", text, &hovered)) {
            const tools::t_there there;
            pick(outer->id);
        }
        accessibility::name(name_of(*outer).c_str());
        if (hovered)
            marked = outer->id;
        core::pop_id();
    }
}

void t_widgets::problems(const t_node& node) {
    const style::t_tone color = style::themes::active.toast.kinds[widgets::toast_warning];
    if (node.repeated)
        tools::explain(("One before it has the same label, so this one can't be used. \"" + name_of(node) + "##2\" is another one that shows the same text.").c_str(), color);
    if ((node.is_item || node.repeated) && !can_be_said(node.name))
        tools::explain("A screen reader can't say what it is. accessibility::name(\"...\") after it gives it a name, a tooltip does too.", color);
}

static std::string state_of(const t_node& node) {
    std::string out;
    const auto add = [&](bool is, const char* yes, const char* no = nullptr) {
        if (const char* const word = is ? yes : no)
            (out += out.empty() ? "" : ", ") += word;
    };
    using namespace accessibility;
    if (can_toggle(node))
        add(node.state & state_on, "on", "off");
    if (node.state & state_opens)
        add(node.state & state_open, "open", "closed");
    add(node.state & state_picked, "picked");
    add(node.state & state_disabled, "disabled");
    add(node.state & state_read_only, "read only");
    add(node.state & state_focused, "has the keyboard");
    add(node.state & state_hidden, "out of view");
    return out;
}

void t_widgets::facts(const t_node& node) {
    float scale;
    {
        const tools::t_there there;
        scale = style::scale;
    }
    fact("size", size_text(node.rect.size() / scale) + (scale == 1.f ? "" : ", " + size_text(node.rect.size()) + " at " + tools::number(scale * 100.f, 0) + "%"));
    fact("place", tools::number(rounded(node.rect.min.x), 0) + ", " + tools::number(rounded(node.rect.min.y), 0), "Its top left corner, in pixels of the window");
    if (const std::string text = state_of(node); !text.empty())
        fact("state", text, node.state & accessibility::state_hidden ? "A click on it in the list above scrolls to it" : nullptr);
    if (const std::string text = node.value.substr(0, node.value.find('\n')); !text.empty())
        fact("value", text, text != node.value ? node.value.substr(0, 400).c_str() : nullptr);
    if (accessibility::has_range(node))
        fact("range", tools::number(node.min, 2) + " to " + tools::number(node.max, 2));
    if (!node.help.empty() && node.help != node.name)
        fact(node.is_item ? "tooltip" : "about", node.help);
    for (const char* const shader : found.shaders)
        fact("shader", shader, "Its parameters are on the Shaders page");
}

void t_widgets::code() {
    tools::heading("In your code");
    if (found.code.empty()) {
        tools::explain(!found.placed ? "Looking it up..." : picked == tree().nodes[0].id ? "It's what everything is in" :
#ifdef _WIN32
            "The program doesn't know. A debug build does, with its .pdb next to it.");
#else
            "The program doesn't know. A debug build does, when llvm-symbolizer or addr2line is installed.");
#endif
        return;
    }
    for (int i = 0; i < (int)found.code.size(); i++) {
        const tools::t_code_place& place = found.code[i];
        const std::string line = ":" + std::to_string(place.line), text = place.file.substr(place.file.find_last_of("/\\") + 1) + line;
        core::push_id(i);
        bool hovered;
        const bool pressed = link("##place", text, &hovered);
        widgets::tooltip((place.file + line).c_str());
        accessibility::name(text.c_str());
        if (pressed && !tools::open_in_editor(place)) {
            platform::set_clipboard(place.file + line);
            widgets::toast("Copied. With CELOSUI_EDITOR set it opens in an editor, see the README.", widgets::toast_success, 5.f, "code");
        }
        core::same_line(whole(10.f * style::scale));
        const t_vec2 pos = core::cursor();
        const std::string function = place.function + "()";
        const std::string_view fits = render::text::fitting(function, core::room().x);
        core::layout(t_vec2(core::room().x, core::font_size() + 2.f), style::frame::size_padding.y);
        tools::text(pos + t_vec2(0.f, 1.f), std::string(fits), tools::faint());
        core::pop_id();
    }
}

void t_widgets::drawn_with() {
    tools::heading("What it looks like");
    if (!found.looked) {
        tools::explain("Trying out what it's drawn with...");
        return;
    }
    if (const t_node* const other = found.drawn_by != picked ? tree().find(found.drawn_by) : nullptr)
        tools::explain(("It's drawn by " + name_of(*other) + ", " + tools::kind_of(other->role)).c_str());
    else if (found.filled)
        tools::explain("It draws nothing itself, this is what's in it");
    if (found.values.empty()) {
        tools::explain("No value of the theme changes it");
        return;
    }
    // the ones for its kind of widget first, others have the rest too
    const auto shared = [&](int i) {
        const std::string_view group = values.rows[i].group;
        return group == "colors" || group == "everything" || group == "size" || group == "font" || group == "icon" || group == "effects" || group == "fill";
    };
    std::vector<std::string_view> groups;
    for (const int i : found.values)
        if (!shared(i)) {
            if (std::find(groups.begin(), groups.end(), values.rows[i].group) == groups.end())
                groups.push_back(values.rows[i].group);
            values.draw_row(i, true);
        }
    for (const std::string_view group : groups) { // the ones for when it's hovered or the like
        std::vector<int> rest;
        for (int i = 0; i < (int)values.rows.size(); i++)
            if (values.rows[i].group == group && std::find(found.values.begin(), found.values.end(), i) == found.values.end())
                rest.push_back(i);
        if (!rest.empty())
            widgets::fold(("More of " + std::string(group)).c_str(), { .about = "not used by it right now" }, [&] {
                for (const int i : rest)
                    values.draw_row(i, true);
            });
    }
    if (std::any_of(found.values.begin(), found.values.end(), shared)) {
        tools::space(4.f);
        tools::explain("What it shares with others:");
        for (const int i : found.values)
            if (shared(i))
                values.draw_row(i, true);
    }
}

void t_widgets::about(const t_node& node) {
    path(node);
    const std::string kind = node.name.empty() ? "" : kind_of(node);
    t_typeface* const bold = style::themes::active.fonts.bold.get();
    const float gap = whole(8.f * style::scale);
    const std::string name(render::text::fitting(name_of(node), core::room().x - (kind.empty() ? 0.f : gap + width_of(kind)), bold));
    tools::heading(name.c_str(), 0.f);
    if (!kind.empty())
        tools::text(t_vec2(core::last.rect.max.x + gap, text_y(core::last.rect)), kind, tools::faint());
    problems(node);
    facts(node);
    if (!found.tried && built > 2) {
        tools::space(6.f);
        tools::explain("Where it's made and what it's drawn with can only be found out when the app's frames come from ui::render() or ui::build().");
        return;
    }
    code();
    drawn_with();
    if (waits)
        ui::animate();
}

void t_widgets::draw() {
    const style::scoped aligned(style::layout::align, 0.f);
    if (shown != picked) { // from the top
        shown = picked;
        core::show(core::surface()->id, t_rect(core::cursor(), core::cursor() + t_vec2(1.f, 1.f)));
    }
    if (const t_node* const node = picked ? tree().find(picked) : nullptr)
        about(*node);
    else
        tools::explain(picked ? "It isn't in the window right now." : "Point at something in the app's window or pick it here, to see what it is, where in the code it's made and what it's drawn with.");
    values.show_where();
}

std::unique_ptr<tools::t_page> celosia::tools::widgets_page() { return std::make_unique<t_widgets>(); }
