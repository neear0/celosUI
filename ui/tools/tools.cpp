#include "pages.h"

// the window of tools::open(). it's one of the app's like any other, but its look is its own: what's changed in the app's
// theme with it doesn't change the tools

using namespace celosia;

static const struct { const char* name; std::unique_ptr<tools::t_page> (*make)(); } all_pages[] = { { "Widgets", tools::widgets_page }, { "Look", tools::look_page }, { "Shaders", tools::shaders_page }, { "Costs", tools::costs_page } };

namespace {
    struct t_session { // for as long as it's open
        std::string about; // which window, see windows::name()
        std::unique_ptr<tools::t_page> pages[count(all_pages)]; // once they showed

        ~t_session() { leave(); }
        void leave();
        void show(int which);
        void point();
        void draw();
    };
}
static const std::string* about_window = nullptr; // while a page does something
static std::weak_ptr<t_session> current;
static int page = 0; // the one that shows, also when they're opened again
static const ui::t_kept kept(ui::of_app, current, page);

static ui::t_state* there() { return !about_window || about_window->empty() ? nullptr : windows::state(*about_window); }
tools::t_there::t_there() : in(there()) {}

void t_session::leave() {
    const style::scoped about_it(about_window, &about);
    if (pages[page] && (about.empty() || windows::state(about)))
        pages[page]->leave();
}

void t_session::show(int which) {
    if (which != page)
        leave();
    page = which;
    if (!pages[page])
        pages[page] = all_pages[page].make();
}

void t_session::point() {
    const style::scoped about_it(about_window, &about);
    show(0);
    pages[page]->point();
}

void t_session::draw() {
    if (!about.empty() && !windows::state(about)) { // it was closed
        platform::close();
        return;
    }
    const style::scoped about_it(about_window, &about);
    if (style::themes::active.name != style::themes::graphite.name) { // the first time
        style::themes::t_theme theme = style::themes::graphite;
        theme.sizes.titlebar = 34.f;
        theme.sizes.spacing_y = 6.f;
        theme.sizes.frame_padding_y = 6.f; // there's a lot to show
        style::themes::set(theme, true);
        style::titlebar::buttons = true;
        style::titlebar::button_size = 26.f * style::scale;
    }

    variables::title.accent = about.empty() ? "" : " " + about.substr(0, about.find("##"));
    window::begin("tools", t_vec2(0.f, 0.f), ui::size);
    render::background();
    render::titlebar();
    const float side = whole(14.f * style::scale), top = style::titlebar::height + whole(4.f * style::scale);
    const core::t_cell_before before = core::begin_cell(t_rect(t_vec2(side, top), t_vec2(ui::size.x - side, ui::size.y)), true);
    const char* names[count(all_pages)];
    for (int i = 0; i < count(names); i++)
        names[i] = all_pages[i].name;
    int next = page;
    widgets::underline_tabs("##pages", &next, names, count(names));
    show(next);
    pages[page]->top();
    scroll_area::begin(names[page], core::available() + t_vec2(side, 0.f)); // the scrollbar goes to the window's edge
    const core::t_cell_before all = core::begin_cell(t_rect(core::cursor(), core::cursor() + core::room() - t_vec2(side, 0.f)), true); // everything is as wide as the window
    pages[page]->draw();
    tools::space(10.f);
    core::layout(core::end_cell(all), 0.f);
    scroll_area::end();
    core::end_cell(before);
    window::end();
}

void celosia::tools::open() {
    std::shared_ptr<t_session> session = current.lock();
    const std::string about(windows::name());
    if (about == title)
        return;
    if (!session || !is_open())
        current = session = std::make_shared<t_session>();
    if (session->about != about) {
        session->leave();
        session->about = about;
    }
    windows::open(title, { 460.f, 640.f }, [session] { session->draw(); }, { .resizable = true, .min_size = { 360.f, 300.f }, .apart = true, .own_look = true });
}

void celosia::tools::close() { windows::close(title); }
bool celosia::tools::is_open() { return windows::is_open(title); }

void celosia::tools::point() {
    open();
    if (const std::shared_ptr<t_session> session = current.lock())
        session->point();
}

void celosia::tools::follow_key() {
    if (!key || !input::key_pressed(key, false))
        return;
    if (input::key_down(keys::shift))
        point();
    else
        is_open() ? close() : open();
}

// drawing

style::t_tone celosia::tools::faint() { return style::t_tone(style::tones::text).alpha(0.6f); }

void celosia::tools::space(float height) { core::layout(t_vec2(0.f, whole(height * style::scale))); }

t_vec2 celosia::tools::text(t_vec2 pos, const std::string& text, const style::t_tone& color, float align) {
    const t_vec2 size = render::text::size(text.c_str());
    render::text::draw(core::drawlist(), t_vec2(whole(pos.x - size.x * align), pos.y), color, text.c_str());
    return size;
}

void celosia::tools::explain(const char* text, const style::t_tone& color) {
    const t_vec2 pos = core::cursor();
    const float width = larger(core::room().x, core::font_size() * 4.f);
    const t_vec2 size = whole(core::font()->measure(text, nullptr, 0.f, width) + t_vec2(0.99f, 0.99f));
    core::layout(size, 0.f);
    const bool visible = core::add(t_rect(pos, pos + size), 0);
    accessibility::item(accessibility::e_role::text, nullptr);
    accessibility::name(text); // it can have a ## in it
    if (visible)
        core::drawlist()->text(pos, color, text, nullptr, { .wrap_width = width });
}

void celosia::tools::heading(const char* text, float above) {
    if (above > 0.f && core::cursor().y > core::surface()->cursor_start.y)
        space(above);
    const t_vec2 pos = core::cursor();
    t_typeface* const font = style::themes::active.fonts.bold.get();
    const t_vec2 size = render::text::size(text, nullptr, font);
    core::layout(size, 0.f);
    const bool visible = core::add(t_rect(pos, pos + size), 0);
    accessibility::item(accessibility::e_role::heading, text, { .position = 2 });
    if (visible)
        render::text::draw(core::drawlist(), pos, style::t_tone(style::tones::text), text, nullptr, font);
}

const char* celosia::tools::kind_of(accessibility::e_role role) {
    static const char* const kinds[] = { "the window", "a group", "a text", "an image", "a button", "a checkbox", "a toggle", "a slider", "a number", "a text box", "a progress bar",
        "a combo", "a color", "a list", "an option", "a row", "choices", "a choice", "tabs", "a tab", "a menu", "a menu item", "a dialog", "a message", "a heading", "a link", "a table", "a column", "a row of a table", "a cell" };
    static_assert(count(kinds) == (int)accessibility::e_role::cell + 1);
    return kinds[(int)role];
}

std::string celosia::tools::number(double value, int digits) {
    char text[64];
    snprintf(text, sizeof(text), "%.*f", digits, value);
    return text;
}
