#include <ui/testing/testing.h>
#include <cstring>

// what a text box has besides typing: the menu of a right click, and the middle button that types what's selected on linux. typing itself
// is in checks.cpp

using namespace celosia;
using testing::check;
using accessibility::e_role;

static bool from_the_right = false;

struct t_page : testing::t_app {
    t_page(void (*page)()) : t_app(page) {
        use([] {
            ui::right_to_left = from_the_right;
            platform::set_clipboard("");
            platform::set_selected("");
        });
        settle();
    }
    std::string clipboard() {
        std::string out;
        use([&] { out = platform::clipboard(); });
        return out;
    }
    std::string selected() {
        std::string out;
        use([&] { out = platform::selected(); });
        return out;
    }
    void copies(const std::string& text) { use([&] { platform::set_clipboard(text); }); }
    bool typing() {
        bool out = false;
        use([&] { out = core::typing(); });
        return out;
    }
    t_vec2 middle_of(const testing::t_what& what) {
        const accessibility::t_node* const node = find(what);
        return node ? node->shown.center() : t_vec2(-1.f, -1.f);
    }
    std::string menu() { // what's in the open one, "-" in front of what can't be picked
        std::string out, all = everything();
        for (size_t at = 0, end; at < all.size(); at = end + 1) {
            end = smaller(all.find('\n', at), all.size());
            const std::string line = all.substr(at, end - at);
            if (const size_t item = line.find("menu item \""); item != std::string::npos)
                out += (out.empty() ? "" : ", ") + std::string(line.find("disabled") != std::string::npos ? "-" : "") + line.substr(item + 11, line.find('"', item + 11) - item - 11);
        }
        return out;
    }
};

static std::string name, notes, secret, fixed;
static float number;
static bool own_menu, off;
static int stars;

static void boxes() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    const widgets::disabled all(off);
    widgets::text_box("Name", &name);
    widgets::text_area("Notes", &notes, 3);
    if (own_menu && menu::context()) {
        if (menu::item("Star"))
            stars++;
        menu::separator();
        widgets::text_items();
        menu::end();
    }
    widgets::text_box("Secret", &secret, { .password = true });
    widgets::text_box("Fixed", &fixed, { .read_only = true });
    widgets::number("Number", &number);
    if (widgets::button("Edit"))
        menu::open("edit");
    if (menu::begin("edit")) {
        widgets::text_items();
        menu::end();
    }
    window::end();
}

static void start(const std::string& with = "") {
    name = with;
    notes = secret = fixed = "";
    number = 0.f;
    own_menu = off = false;
    stars = 0;
}

static void menus() {
    start("one two");
    t_page app(boxes);
    app.right_click("Name");
    check(app.menu() == "-Undo, -Redo, -Cut, -Copy, Paste, -Delete, Select all" && !app.typing(), ("a right click on a text box opens a menu: " + app.menu()).c_str());
    app.press(keys::escape);
    check(app.menu().empty() && app.typing(), "escape closes it, and it's typed into then");
    app.type("!");
    check(name.size() == 8 && name.find('!') != std::string::npos, ("nothing was selected by it: " + name).c_str());

    app.copies("three");
    app.right_click("Name");
    app.click("Select all");
    check(app.menu().empty() && app.typing() && app.find("Name")->cursor == 8 && app.find("Name")->anchor == 0, "what's picked closes it, the keyboard is back in the text");
    app.right_click("Name");
    check(app.menu() == "Undo, -Redo, Cut, Copy, Paste, Delete, Select all" && app.find("Name")->anchor == 0, ("a right click on what's selected is about that: " + app.menu()).c_str());
    app.click("Copy");
    check(app.clipboard() == name && app.find("Name")->cursor != app.find("Name")->anchor, "copy, it's still selected");
    app.right_click("Name");
    app.click("Cut");
    check(name.empty() && app.clipboard().size() == 8, "cut");
    app.right_click("Name");
    app.click("Paste");
    app.type("?");
    check(name.size() == 9 && name.ends_with('?'), ("paste, typing goes on after it: " + name).c_str());
    app.right_click("Name");
    app.click("Undo");
    check(name.size() == 8, "undo takes back what was typed");
    app.right_click("Name");
    check(app.menu().starts_with("Undo, Redo, "), "it can be done again then");
    app.click("Redo");
    check(name.size() == 9, "redo");
    app.press("Ctrl+A");
    app.right_click("Name");
    app.click(testing::t_what("Delete"));
    check(name.empty() && app.clipboard().size() == 8, "delete, the clipboard stays as it is");
    app.right_click("Name");
    check(app.menu() == "Undo, -Redo, -Cut, -Copy, Paste, -Delete, -Select all", "there's nothing to select anymore");
    app.click(t_vec2(790.f, 590.f));
    check(app.menu().empty() && app.typing(), "a click somewhere else closes it, typing goes on");
    app.click(t_vec2(790.f, 590.f));
    check(!app.typing(), "the next one ends it");
}

static void with_the_keyboard() {
    start("one two three");
    t_page app(boxes);
    app.click("Name");
    app.press("Home");
    app.press(keys::right, { keys::control, keys::shift });
    app.press(keys::menu);
    const accessibility::t_node* const menu = app.find({ "", e_role::menu }), * const box = app.find("Name");
    check(menu && box && menu->rect.min.y >= box->rect.min.y && menu->rect.min.y <= box->rect.max.y + 8.f, "the menu key opens it at the cursor");
    check(menu && box && (from_the_right ? menu->rect.max.x < box->rect.max.x - 10.f || menu->rect.min.x >= box->rect.min.x : menu->rect.min.x > box->rect.min.x + 10.f && menu->rect.min.x < box->rect.center().x), "where that is in the text");
    app.press("Down");
    app.press("Enter");
    check(app.menu().empty() && !app.clipboard().empty() && app.typing(), "the arrows go through it and enter picks one");
    app.press(keys::f1 + 9, { keys::shift });
    check(!app.menu().empty(), "shift+f10 as well");
    const int cursor = app.find("Name")->cursor;
    app.press(keys::escape);
    check(app.menu().empty() && app.typing() && app.find("Name")->cursor == cursor, "after escape everything is where it was");
    app.type("x");
    check(name.starts_with("x"), ("what was selected still is, it's typed over: " + name).c_str());
}

static void kinds_of_boxes() {
    start();
    secret = "word", fixed = "as it is", notes = "first\nsecond";
    t_page app(boxes);
    app.press("Tab");
    app.press("Tab");
    app.press("Tab");
    app.press(keys::menu);
    check(app.menu() == "-Undo, -Redo, -Cut, -Copy, Paste, Delete, Select all", ("a password can't be copied: " + app.menu()).c_str());
    app.copies("other");
    app.click("Paste");
    check(secret == "other", "only pasted");
    app.press("Enter");
    app.press("Tab");
    app.press(keys::menu);
    check(app.menu() == "Copy, Select all", ("one that can't be changed only has what's possible: " + app.menu()).c_str());
    app.click("Copy");
    check(app.clipboard() == "as it is", "that can be copied");

    app.copies("12.5");
    app.click("Number");
    app.press("Ctrl+A");
    app.right_click("Number");
    app.click("Paste");
    check(app.value("Number") == "12.5" && app.typing() && number == 0.f, ("a number is typed into like a text: " + app.value("Number")).c_str());
    app.right_click("Number");
    app.click("Undo");
    check(app.value("Number") == "0", "and what was typed can be taken back");
    app.press("Ctrl+Y");
    app.press("Enter");
    check(number == 12.5f, "enter makes it the value");

    app.copies("a\nb");
    app.right_click("Notes");
    app.click("Paste");
    check(notes.size() == 15 && notes.find("a\nb") != std::string::npos, "in several lines");
    off = true;
    app.click(app.middle_of("Name"), input::right);
    check(app.menu().empty(), "one that's disabled has none");
}

static void of_the_app() {
    start();
    own_menu = true;
    notes = "text";
    t_page app(boxes);
    app.right_click("Notes");
    check(app.menu() == "Star, -Undo, -Redo, -Cut, -Copy, Paste, -Delete, Select all", ("the app's menu comes instead, with the same in it: " + app.menu()).c_str());
    app.click("Select all");
    check(app.typing() && app.find("Notes")->anchor == 0 && app.find("Notes")->cursor == 4, "that works there too");
    app.press(keys::menu);
    check(app.menu().starts_with("Star, -Undo, -Redo, Cut"), "also with the keyboard");
    app.press("Enter");
    check(stars == 1 && app.typing(), "and so do the app's own");
    app.right_click("Name");
    check(app.menu().starts_with("-Undo"), "the other boxes have theirs");
    app.press(keys::escape);

    app.click("Notes");
    app.press("Ctrl+A");
    app.click("Edit");
    check(app.menu() == "-Undo, -Redo, Cut, Copy, Paste, Delete, Select all", ("a menu of the window is about the box that was typed into: " + app.menu()).c_str());
    app.click("Cut");
    check(notes.empty() && app.clipboard() == "text" && app.typing(), "and goes back there");
}

static void with_dialogs() {
    static std::string inside;
    static bool answered;
    inside = "inside", answered = false;
    start("one two");
    t_page app([] {
        boxes();
        if (input::shortcut("Ctrl+S"))
            dialog::open("Save it?");
        if (dialog::begin("Save it?")) {
            widgets::text_box("As", &inside);
            if (widgets::button("Yes")) {
                answered = true;
                dialog::close();
            }
            dialog::end();
        }
    });
    app.click("Name");
    app.press("End");
    app.press(keys::left, { keys::control, keys::shift });
    const int cursor = app.find("Name")->cursor, anchor = app.find("Name")->anchor;
    app.press("Ctrl+S");
    check(app.has("Save it?") && cursor != anchor, "a dialog that's opened while something is typed");
    app.right_click("As");
    app.click("Select all");
    app.right_click("As");
    app.click("Cut");
    check(inside.empty() && app.clipboard() == "inside" && app.typing() && app.has("Save it?"), "a text box in it has its menu as well");
    app.click("Yes");
    check(answered && !app.has("Save it?") && app.typing(), "typing goes on where it was when it closes");
    check(app.find("Name")->cursor == cursor && app.find("Name")->anchor == anchor, "with the same selected");
    app.click("Number");
    app.press("Ctrl+A");
    app.type("7");
    app.press("Ctrl+S");
    check(number == 7.f && app.has("Save it?"), "a number is taken before that");
    app.press(keys::escape);
    app.type("8");
    app.press("Enter");
    check(number != 7.f && app.typing(), "and typed into again after it");

    app.right_click("Name");
    app.press(keys::escape);
    app.click(app.middle_of("Name"), input::right);
    app.click(app.middle_of("Notes"), input::right);
    if (app.menu().empty()) // the first click only closed the other one
        app.click(app.middle_of("Notes"), input::right);
    app.copies("there");
    app.click("Paste");
    check(notes == "there" && name == "one two", "a right click on another box is about that one");
}

static void in_a_table() {
    struct t_row { std::string number, name; };
    static std::vector<t_row> rows;
    static int picked;
    rows = { { "one", "first" }, { "two", "second" }, { "three", "third" } };
    picked = -1;
    start();
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        widgets::table("Files", rows, {
            { "Number", &t_row::number, { .width = layout::fixed(200.f) } },
            { "Name", [](t_row& row) { widgets::text_box("##name", &row.name, { .width = 150.f }); }, { .width = layout::fixed(200.f) } } }, { .picked = &picked });
        if (menu::context("rows")) {
            menu::item("Open");
            menu::end();
        }
        window::end();
    });
    app.click(app.middle_of("two"), input::right);
    check(app.menu() == "Open" && picked == 1, ("a right click on a row opens the row's menu: " + app.menu()).c_str());
    app.press(keys::escape);
    const t_rect row = app.find("two")->shown, columns = app.find("Name")->shown;
    app.click(t_vec2(columns.center().x, row.center().y), input::right);
    check(app.menu().starts_with("-Undo, -Redo, "), ("one on a text box in it opens that one's: " + app.menu()).c_str());
    app.click("Select all");
    app.type("new");
    check(rows[1].name == "new", "and is about its text");
}

static void middle_button() {
    start("one two three");
    t_page app(boxes);
    app.double_click("Name");
    const std::string word = app.selected();
    check(!word.empty() && name.find(word) != std::string::npos && app.clipboard().empty(), ("a word that's selected with the mouse is there for the middle button: " + word).c_str());
    app.click(app.middle_of("Notes"), input::middle);
    check(notes == word && app.typing(), "which types it where it's clicked");
    app.type(".");
    check(notes == word + ".", "typing goes on there");
    app.press("Ctrl+Z");
    app.press("Ctrl+Z");
    check(notes.empty(), "it can be taken back");
    app.click("Name");
    app.press("Home");
    app.press(keys::right, { keys::shift });
    app.press(keys::right, { keys::shift });
    check(app.selected() == "on", "so is what's selected with the keys");
    app.click(t_vec2(790.f, 590.f));
    app.press("Tab");
    check(app.selected() == "on", "but not what tab selects");
    secret = "word";
    app.click("Secret");
    app.press("Ctrl+A");
    check(app.selected() == "on", "and never a password");
    fixed = "as it is";
    app.click(app.middle_of("Fixed"), input::middle);
    check(fixed == "as it is", "what can't be changed stays as it is");
    app.use([] { platform::set_selected(""); });
    app.press(keys::escape);
    app.click(app.middle_of("Name"), input::middle);
    check(!app.typing() && name == "one two three", "without anything selected it does nothing");
}

static void in_markdown() {
    static std::string opened;
    opened.clear();
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        opened += widgets::markdown("##text", "Some words and [a link](https://example.com/page) in them.\n\nMore of them.", { .opens_links = false });
        window::end();
    });
    app.right_click(testing::t_what("a link", e_role::link));
    check(app.menu() == "Copy the link, -Copy, Select all" && opened.empty(), ("a link in a text: " + app.menu()).c_str());
    app.click("Copy the link");
    check(app.clipboard() == "https://example.com/page" && opened.empty(), "its address is copied");
    const accessibility::t_node* const text = app.find("More of them.");
    app.click(text->shown.center(), input::right);
    check(app.menu() == "-Copy, Select all", ("next to one it's about the text: " + app.menu()).c_str());
    app.click("Select all");
    const std::string all = "Some words and a link in them.\n\nMore of them.";
    check(app.selected() == all, "all of it is selected");
    app.click(app.middle_of("More of them."), input::right);
    app.click("Copy");
    check(app.clipboard() == all, "and copied");
    app.click(t_vec2(790.f, 590.f));
    app.press("Tab");
    app.press(keys::menu);
    check(app.menu().starts_with("Copy the link"), "the menu key is about the link that the keyboard is on");
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    menus();
    with_the_keyboard();
    kinds_of_boxes();
    of_the_app();
    with_dialogs();
    in_a_table();
    middle_button();
    in_markdown();
    return testing::finish();
}
