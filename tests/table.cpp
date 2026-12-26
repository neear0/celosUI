#include <ui/testing/testing.h>
#include <algorithm>
#include <cstring>
#include <utility>

// widgets::table(): what's in it, picking rows, the keys, what it's sorted by and searched for, and what the user makes of its columns

using namespace celosia;
using accessibility::e_role;
using testing::check;

static bool from_the_right = false;

struct t_file {
    std::string name;
    double size = 0.0;
    int64_t changed = 0;
    bool shared = false;
};
static std::vector<t_file> files;
static widgets::t_table_result result;
static widgets::t_table_options options;
static int picked = -1, opened = -1, changes = 0, asked = 0;
static widgets::t_picked_rows picks;
static std::string columns, find;

static std::vector<t_file> some_files(int count) { // "File 0" and so on, the sizes and dates all mixed up
    std::vector<t_file> out;
    for (int i = 0; i < count; i++)
        out.push_back({ "File " + std::to_string(i), (double)((int64_t)i * 7919 % 1009) / 10.0, (int64_t)i * 104729 % 1299709, i % 3 == 0 });
    return out;
}

static void page() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    result = widgets::table("Files", files, {
        { "Name", [](const t_file& file) -> const std::string& { asked++; return file.name; } },
        { "Size", &t_file::size, { .digits = 1, .unit = " MB" } },
        { "Changed", &t_file::changed },
        { "Shared", &t_file::shared },
    }, options);
    if (!core::measuring() && !core::trial) {
        changes += result.changed;
        opened = result.opened >= 0 ? result.opened : opened;
    }
    window::end();
}

struct t_page : testing::t_app {
    explicit t_page(void (*page)() = ::page) : t_app(page) {
        use([] { ui::right_to_left = from_the_right; });
        settle();
    }
    void hold(int key, bool down = true) { use([=] { input::add_key(key, down); }); }
    bool click_with(int key, const testing::t_what& what) {
        hold(key);
        const bool done = click(what);
        hold(key, false);
        settle();
        return done;
    }
    std::vector<const accessibility::t_node*> rows() { // those that show, from the first one
        std::vector<const accessibility::t_node*> out;
        use([&] {
            for (int i = 0; i < accessibility::tree().count; i++)
                if (const accessibility::t_node& node = accessibility::tree().nodes[i]; node.role == e_role::table_row && !(node.state & accessibility::state_hidden))
                    out.push_back(&node);
        });
        return out;
    }
    std::string first() { return rows().empty() ? "" : cell(*rows()[0]); }
    std::string last() { return rows().empty() ? "" : cell(*rows().back()); }
    std::string cell(const accessibility::t_node& row) { return row.name.substr(0, row.name.find(',')); }
    std::string focused() { // the row the keyboard is on
        for (const accessibility::t_node* row : rows())
            if (row->state & accessibility::state_focused)
                return cell(*row);
        return "";
    }
};
static const auto column = [](std::string_view name) { return testing::t_what(name, e_role::column); };

static void start(int count) { // what each of them starts with
    files = some_files(count);
    options = { .picked = &picked };
    picked = opened = -1;
    changes = asked = 0;
    picks.clear();
    columns.clear(), find.clear();
}

static void what_is_in_it() {
    start(1000);
    t_page app;
    const accessibility::t_node* const table = app.find({ "Files", e_role::table });
    check(table && table->count == 1000 && result.count == 1000, "it says how many rows there are");
    check(app.has(column("Name")) && app.has(column("Size")) && app.has(column("Changed")) && app.has(column("Shared")), "the names of the columns are on top");
    const auto rows = app.rows();
    check(rows.size() > 10 && rows.size() < 40 && rows[0]->name == "File 0, 0.0 MB, 0, Shared" && rows[1]->name == "File 1, 85.6 MB, 104729", "and under them what the functions of the app make of the first rows");
    check(rows[1]->position == 2 && rows[1]->count == 1000 && rows[1]->first >= 0, "each says the how manieth it is");
    app.settle();
    asked = 0;
    app.frames(1);
    check(asked > 0 && asked <= (int)rows.size() + 2, "only the ones that show are asked for");

    app.wheel({ "File 5", e_role::cell }, -3.f);
    check(app.first() != "File 0" && !app.has("File 0"), "it scrolls");
    app.click(app.first());
    const std::string here = app.first();
    app.press(keys::end);
    check(app.last() == "File 999" && picked == 999, "up to the last one");

    files.clear();
    options.empty = "No files here";
    app.settle();
    check(app.rows().empty() && app.has("No files here") && result.count == 0, "without any it says so");
    files = some_files(3);
    app.settle();
    check(app.rows().size() == 3 && !app.has("No files here"), "until there are some");
}

static void picking_one() {
    start(100);
    t_page app;
    app.click("File 3");
    check(picked == 3 && changes == 1 && app.on({ "File 3, 55.0 MB, 314187, Shared", e_role::table_row }), "a click picks a row");
    app.click("File 5");
    check(picked == 5 && changes == 2, "another one that one");
    app.wait(1.0);
    app.click("File 5");
    check(picked == 5 && changes == 2 && opened == -1, "the same one again changes nothing");
    app.press(keys::down);
    check(picked == 6, "down goes to the next");
    app.press(keys::up);
    app.press(keys::up);
    check(picked == 4 && app.focused() == "File 4", "up to the one before");
    app.press(keys::home);
    check(picked == 0, "home to the first");
    app.press(keys::up);
    check(picked == 0, "where up stays");
    app.press(keys::page_down);
    check(picked > 5 && picked < 30, "page down goes on by as many as show");
    const int page = picked;
    app.press(keys::page_down);
    check(picked == page * 2 && app.has("File " + std::to_string(picked)), "and once more, with the row in view");
    app.press(keys::page_up);
    check(picked == page, "page up goes back");
    app.press(keys::end);
    check(picked == 99, "end to the last");
    app.press(keys::enter);
    check(opened == 99, "enter opens it");
    opened = -1;
    app.press(keys::down, { keys::control });
    app.press(keys::up, { keys::control });
    app.press(keys::up, { keys::control });
    check(picked == 99 && app.focused() == "File 97", "with ctrl the arrows only go there");
    app.press(keys::space, { keys::control });
    check(picked == 97, "where ctrl and space pick it");
    app.press(keys::space, { keys::control });
    check(picked == -1, "and once more none");
    app.press(keys::space);
    check(picked == 97 && opened == -1, "so does space");
    app.press(keys::home);
    app.double_click("File 7");
    check(opened == 7 && picked == 7, "a double click opens a row");
    opened = -1;
    app.click("File 8");
    app.click("File 9");
    check(opened == -1 && picked == 9, "two clicks on two rows don't");

    files.resize(4);
    app.settle();
    picked = 2, changes = 0;
    app.settle();
    app.click(t_vec2(300.f, 500.f));
    check(picked == -1 && changes == 1, "a click under the last row picks none");
    picked = 1;
    app.settle();
    app.click(column("Name"));
    app.press(keys::tab); // only shows where the keyboard is
    app.press(keys::tab);
    app.press(keys::down);
    check(picked == 2, "the keys go on from the row that the app picked");
    app.click_with(keys::control, "File 2");
    check(picked == -1, "a click with ctrl lets go of it");
}

static void picking_many() {
    start(200);
    options.picked = &picks;
    t_page app;
    const auto are = [](std::initializer_list<int> rows) { return picks.all() == std::vector<int>(rows); };
    app.click("File 3");
    check(are({ 3 }) && changes == 1, "a click picks one of many");
    app.click_with(keys::control, "File 5");
    app.click_with(keys::control, "File 8");
    check(are({ 3, 5, 8 }), "ctrl one more");
    app.click_with(keys::control, "File 5");
    check(are({ 3, 8 }), "and lets go of one that was");
    app.click_with(keys::shift, "File 7");
    check(are({ 5, 6, 7 }), "shift picks all of them from there");
    app.click_with(keys::shift, "File 2");
    check(are({ 2, 3, 4, 5 }), "or up to one before it");
    app.press(keys::down, { keys::shift });
    app.press(keys::down, { keys::shift });
    check(are({ 4, 5 }), "with the arrows too");
    app.press(keys::down);
    check(are({ 5 }), "without shift it's one again");
    app.press(keys::down, { keys::control });
    app.press(keys::down, { keys::control });
    check(are({ 5 }) && app.focused() == "File 7", "with ctrl the keyboard goes on alone");
    app.press(keys::space, { keys::control });
    check(are({ 5, 7 }), "and adds the one it's at");
    app.press(keys::end, { keys::shift });
    check(picks.count() == 193 && !picks.has(5) && picks.has(7) && picks.has(199), "shift and end pick all up to the last one");
    app.press("Ctrl+A");
    check(picks.count() == 200 && app.focused() == "File 199", "ctrl+a all there are");
    app.click("File 190");
    check(are({ 190 }), "a click is one again");

    app.press(keys::home);
    app.drag("File 2", t_vec2(0.f, app.find("File 6")->rect.min.y - app.find("File 2")->rect.min.y));
    check(are({ 2, 3, 4, 5, 6 }), "dragging picks what it goes over");
    app.click("File 9");
    app.use([&] { input::add_mouse_button(0, true); });
    app.frames(2);
    app.use([&] { input::add_mouse_pos(t_vec2(300.f, 700.f)); });
    app.wait(1.0);
    const int far_down = picks.count();
    app.use([&] { input::add_mouse_pos(t_vec2(300.f, 300.f)); });
    app.frames(3);
    app.use([&] { input::add_mouse_button(0, false); });
    app.settle();
    check(far_down > 40 && picks.has(9) && picks.count() > 20 && picks.count() < far_down, "and goes on while the mouse is outside");
    app.click(app.last());
    check(picks.count() == 1, "it's over once the button is up");

    widgets::t_picked_rows a, b;
    a.set(3), a.set(200), a.set(3), a.set(64);
    check(a.count() == 3 && a.all() == std::vector<int>({ 3, 64, 200 }) && a.has(64) && !a.has(65) && !a.has(-1) && !a.has(100000), "the app can look at them");
    b.set(3), b.set(64);
    check(!(a == b), "and compare them");
    a.set(200, false), b.set(1000, false);
    check(a == b, "however they came to be");
    a.set(-5);
    check(a.count() == 2, "a row before the first isn't one");
}

static void sorting() {
    start(300);
    t_page app;
    app.click(column("Size"));
    double before = 1e9;
    bool ordered = app.rows().size() > 5;
    const auto size_of = [&](const accessibility::t_node& row) { return files[atoi(app.cell(row).c_str() + 5)].size; };
    for (const accessibility::t_node* row : app.rows())
        ordered &= std::exchange(before, size_of(*row)) >= size_of(*row);
    check(ordered && app.value(column("Size")) == "Descending", "a click on a column's name sorts by it, the largest number first");
    app.click(column("Size"));
    check(size_of(*app.rows()[0]) == 0.0 && app.value(column("Size")) == "Ascending", "one more turns it around");
    app.click(column("Size"));
    check(app.first() == "File 0" && app.value(column("Size")).empty(), "and the third puts them back");
    app.click(column("Name"));
    check(app.rows()[2]->name.starts_with("File 2,") && app.rows()[10]->name.starts_with("File 10,"), "texts begin with the first one, and 2 comes before 10");
    app.click(column("Name"));
    check(app.first() == "File 299", "or the last one");
    app.click(column("Shared"));
    check(app.first() == "File 297", "those that are the same stay in the order they had");

    app.click(app.first());
    check(picked == 297, "what's picked is the app's index");
    app.click(column("Name"));
    check(picked == 297 && app.has("File 297") && app.first() != "File 0", "it's still that row in another order, and stays in view");
    app.press(keys::tab);
    app.press(keys::tab);
    app.press(keys::down);
    check(picked == 298 && app.has("File 298"), "and where the keys go on from");

    files[298].name = "A new name";
    app.settle();
    check(app.first() == "A new name" || app.has("A new name"), "a row that changes goes to where it belongs");
    app.press(keys::home);
    check(app.first() == "A new name" && picked == 298, "on top");
    files.push_back({ "Another one" });
    app.settle();
    app.press(keys::down);
    check(picked == 300, "a new one too");
    files.erase(files.begin() + 5, files.end());
    app.settle();
    check(app.rows().size() == 5 && app.first() == "File 0" && result.count == 5, "those that are gone don't show");
}


static void searching() {
    start(1000);
    for (t_file& file : files)
        file.size = 0.5, file.changed = 0;
    files[70].name = "M\xC3\xBCller 5", files[71].size = 85.6;
    static std::string words;
    words.clear();
    t_page app([] {
        options.find = words;
        page();
    });
    app.click("File 5");
    const auto find = [&](const char* what) {
        words = what;
        app.settle();
        return result.count;
    };
    check(find("file 99") == 19 && app.first() == "File 99", "only rows with the words show");
    check(picked == 5, "what's picked stays picked");
    check(find("99 file") == 19 && find("FILE 999") == 1 && app.first() == "File 999", "in any order, large or small");
    check(find("muller") == 1 && app.first() == files[70].name, "without the dots");
    check(find("85.6") == 1 && app.first() == "File 71", "numbers are found the way they're written");
    check(find("nothing like that") == 0 && app.has("Nothing found"), "without any it says so");
    find("99");
    app.click(column("Name"));
    app.click(column("Name"));
    check(app.first() == "File 999", "what's found is sorted");
    app.click("File 199");
    check(picked == 199, "and can be picked");
    check(find("") == 1000 && app.has("File 199") && app.first() != "File 999", "without words all are back, with the picked one where it was");
    files.push_back({ "File 1000" });
    check(find("file 1000") == 1 && app.first() == "File 1000", "a new row is found");
    files.push_back({ "File 1000 b" });
    app.settle();
    check(result.count == 2, "also when it comes while they're searched");
    files[3].name = "File 1000 c";
    app.wait(1.0);
    check(result.count == 3, "and one that has another name now");
}

static void from_the_search_box() {
    start(1000);
    static std::string words;
    words.clear();
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        widgets::text_box("Find", &words);
        result = widgets::table("Files", files, { { "Name", &t_file::name } }, { .picked = &picked, .find = words });
        opened = result.opened >= 0 && !core::trial ? result.opened : opened;
        window::end();
    });
    const auto typing = [&] { return (app.find({ "Find", e_role::text_box })->state & accessibility::state_focused) != 0; };
    const auto said = [&](const char* text) {
        bool is = false;
        app.use([&] { is = accessibility::announced == text; });
        return is;
    };
    app.click({ "Find", e_role::text_box });
    app.type("file 77");
    check(app.first() == "File 77" && picked == -1, "what's typed is searched");
    app.press(keys::down);
    check(picked == 77 && typing(), "down picks the first one while the keyboard stays in the text box");
    check(said("File 77"), "a reader reads it out loud");
    app.press(keys::down);
    check(picked == 177 && said("File 177"), "and goes on to the next");
    app.press(keys::up);
    app.press(keys::enter);
    check(opened == 77 && typing(), "enter opens it");
    app.type("7");
    check(app.first() == "File 777" && picked == 77, "more can be typed");
    opened = -1;
    app.press(keys::enter);
    check(opened == 777 && picked == 777, "enter opens the first one when none that shows is picked");
    app.press(keys::home);
    app.type("1 ");
    check(words == "1 file 777" && result.count == 0, "the other keys are the text box's");
}

static void rows_that_vanish() {
    start(100);
    options.picked = &picks;
    t_page app;
    app.click("File 5");
    app.click_with(keys::control, "File 7");
    changes = 0;
    files.resize(6);
    app.settle();
    check(picks.all() == std::vector<int>({ 5 }) && changes == 1, "rows that the app doesn't have anymore aren't picked");
    files.clear();
    app.settle();
    check(picks.count() == 0 && changes == 2, "none is without any");
    options.picked = &picked;
    files = some_files(10);
    t_page one;
    one.click("File 9");
    files.pop_back();
    one.settle();
    check(picked == -1 && one.focused() == "File 8", "when the last one goes the keyboard is on the one before it");
    one.press(keys::up);
    check(picked == 7, "and goes on from there");

    options.picked = &picks;
    files = some_files(200000);
    t_page many([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        result = widgets::table("Files", files, { { "Name", &t_file::name, { .key = true } } }, options);
        window::end();
    });
    many.click("File 5");
    many.press("Ctrl+A");
    check(picks.count() == 200000, "very many can be picked");
    files.erase(files.begin() + 100000);
    many.settle();
    check(picks.count() == 0, "when some of those move none stays picked, instead of others");
}

static void its_columns() {
    start(500);
    options.columns = &columns;
    t_page app;
    const auto width = [&](const char* name) { return app.find(column(name))->rect.width(); };
    const auto left = [&](const char* name) { return app.find(column(name))->rect.min.x; };
    const auto edge = [&](const char* name) { return t_vec2(from_the_right ? app.find(column(name))->rect.min.x : app.find(column(name))->rect.max.x, app.find(column(name))->rect.center().y); };
    const auto pull = [&](t_vec2 from, float by) {
        app.use([&] { input::add_mouse_pos(from); });
        app.frames(3);
        app.use([] { input::add_mouse_button(0, true); });
        app.frames(2);
        for (int i = 1; i <= 5; i++) {
            app.use([&] { input::add_mouse_pos(from + t_vec2(by * i / 5.f * (from_the_right ? -1.f : 1.f), 0.f)); });
            app.frames(1);
        }
        app.frames(2);
        app.use([] { input::add_mouse_button(0, false); });
        app.settle();
    };
    check(columns.empty(), "nothing is written down of columns the way the app has them");
    const float size_before = width("Size"), all = width("Name") + width("Size") + width("Changed") + width("Shared");
    pull(edge("Size"), 40.f);
    check(fabsf(width("Size") - size_before - 40.f) < 1.5f, "the edge of a column makes it wider");
    check(fabsf(width("Name") + width("Size") + width("Changed") + width("Shared") - all) < 1.5f, "one that takes the room that's left makes up for it");
    check(columns.starts_with("\"Name\" \"Size\" ") && columns.ends_with(" \"Changed\" \"Shared\""), "it's written down");
    app.use([] { style::set_scale(2.f); });
    app.settle();
    check(fabsf(width("Size") - (size_before + 40.f) * 2.f) < 3.f, "on a screen with a larger scale it's as wide for the eye");
    app.use([] { style::set_scale(1.f); });
    app.settle();
    pull(edge("Size"), -400.f);
    check(width("Size") >= 20.f && width("Size") < 40.f, "it can't be made too small to grab");
    const t_vec2 at = edge("Size");
    app.click(at, 0, 2);
    check(fabsf(width("Size") - size_before) < size_before * 0.5f && width("Size") > 50.f, "two clicks make it as wide as what's in it");

    app.drag(column("Name"), t_vec2((from_the_right ? -0.8f : 0.8f) * width("Size"), 0.f));
    check(from_the_right ? left("Name") < left("Size") && left("Name") > left("Changed") : left("Name") > left("Size") && left("Name") < left("Changed"), "a name that's dragged takes its column along");
    check(app.value(column("Name")).empty(), "it isn't sorted by that");
    check(app.rows()[1]->name.starts_with("85.6 MB, File 1,"), "the rows have it there too");
    app.right_click(column("Changed"));
    check(app.has({ "Changed", e_role::menu_item }) && app.on({ "Changed", e_role::menu_item }), "a right click shows which ones there are");
    app.click({ "Changed", e_role::menu_item });
    check(!app.has(column("Changed")) && app.rows()[1]->name == "85.6 MB, File 1", "and hides one");
    app.click(column("Name"));
    app.click(column("Name"));
    const std::string saved = columns;

    t_page again;
    check(!again.has(column("Changed")) && again.rows()[0]->name.find("File 499") != std::string::npos, "the next time they're the way the user left them");
    check(again.value(column("Name")) == "Descending" && columns == saved, "and sorted by what they were");
    again.right_click(column("Name"));
    for (const char* name : { "Name", "Size" }) {
        again.click({ name, e_role::menu_item });
        again.right_click(column("Shared"));
    }
    check(again.disabled({ "Shared", e_role::menu_item }), "the last one can't be hidden");
    again.click({ "Reset the columns", e_role::menu_item });
    check(columns.empty() && again.first() == "File 0" && again.has(column("Changed")) && again.rows()[1]->name == "File 1, 85.6 MB, 104729", "all of it can be put back");
    columns = "\"Changed\" up \"No such one\" 200 \"Name\" 300";
    again.settle();
    check(again.value(column("Changed")) == "Ascending" && again.find(column("Name"))->rect.width() == 300.f, "the app can say how they are, with names that it doesn't have anymore");
}

static void keys_on_the_names() {
    start(50);
    t_page app;
    app.click(column("Name"));
    app.click(column("Name"));
    app.click(column("Name"));
    app.press(keys::tab);
    const auto forward = from_the_right ? keys::left : keys::right, back = from_the_right ? keys::right : keys::left;
    const auto on = [&](const char* name) { return (app.find(column(name))->state & accessibility::state_focused) != 0; };
    check(on("Name"), "tab stops at the names");
    app.press(forward);
    check(on("Size"), "the arrows go through them");
    app.press(keys::enter);
    check(app.value(column("Size")) == "Descending", "enter sorts by one");
    app.press(keys::space);
    check(app.value(column("Size")) == "Ascending", "so does space");
    const float before = app.find(column("Size"))->rect.width();
    app.press(forward, { keys::shift });
    const float wider = app.find(column("Size"))->rect.width();
    app.press(back, { keys::shift });
    check(wider > before && app.find(column("Size"))->rect.width() < wider, "with shift they make it wider, or less wide");
    app.press(back, { keys::control });
    check(app.rows()[0]->name.starts_with("0.0 MB, File"), "with ctrl it goes in front of the last one");
    app.press(back);
    app.press(forward);
    check(on("Name"), "they go through them the way they are now");
    app.press(keys::tab);
    check(!app.focused().empty(), "tab goes on to the rows");
    app.press(keys::down);
    check(picked >= 0, "where the arrows pick");
    app.press(keys::tab, { keys::shift });
    check(on("Name"), "and back to the name it was on");
}

static void page_with_key() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    result = widgets::table("Files", files, { { "Name", &t_file::name, { .key = true } }, { "Size", &t_file::size } }, options);
    changes += !core::trial && result.changed;
    window::end();
}

static void rows_that_move() { // the app's
    start(300);
    t_page app(page_with_key);
    app.click("File 5");
    files.insert(files.begin(), { "New" });
    app.settle();
    check(picked == 6 && app.focused() == "File 5" && changes == 1, "with a key it's still the same row when there's one more before it");
    app.press(keys::down);
    check(picked == 7, "the keys go on from there");
    std::swap(files[7], files[250]);
    app.settle();
    check(picked == 250, "wherever it goes");
    const float where = app.find("File 6") ? app.find("File 6")->rect.min.y : -1.f;
    check(where > 0.f, "it's still in view");
    files.erase(files.begin(), files.begin() + 100);
    app.settle();
    check(picked == 150 && app.find("File 6") && app.find("File 6")->rect.min.y == where, "in the same place when some before it are gone");
    changes = 0;
    files.erase(files.begin() + 150);
    app.settle();
    check(picked == -1 && changes == 1, "when it's gone none is picked");
    app.press(keys::down);
    check(picked == 151 && !app.focused().empty(), "and the keys go on with the one that took its place");

    options.picked = &picks;
    t_page many(page_with_key);
    many.press(keys::tab);
    many.wheel(many.first(), 100.f);
    many.click(many.first());
    many.click_with(keys::shift, many.rows()[4]->name.substr(0, many.rows()[4]->name.find(',')));
    const std::vector<int> before = picks.all();
    std::vector<std::string> names;
    for (const int row : before)
        names.push_back(files[row].name);
    std::reverse(files.begin(), files.end());
    many.settle();
    bool same = picks.count() == 5;
    for (const int row : picks.all())
        same &= std::find(names.begin(), names.end(), files[row].name) != names.end();
    check(same, "all that are picked are followed");
    const std::vector<t_file> all = files;
    files.clear();
    many.settle();
    files = all;
    many.settle();
    check(picks.count() == 5, "also when there are none for a while");
    files = some_files(1000);
    for (t_file& file : files)
        file.name = "Other " + file.name;
    many.settle();
    check(picks.count() == 0 && many.first() == "Other File 0", "with others it starts from the top");

    many.wheel(many.first(), -5.f);
    const std::string first = many.first();
    files.insert(files.begin(), 20, { "Before" });
    for (int i = 0; i < 20; i++)
        files[i].name += std::to_string(i);
    many.settle();
    check(many.first() == first, "what the user looks at stays when there are more before it");
}

static void deleting() { // the picked ones, the way an app does it
    for (const char* const by : { "", "Size" }) {
        start(1000);
        options.picked = &picks;
        t_page app(page_with_key);
        const auto names = [&] {
            std::vector<std::string> out;
            for (const accessibility::t_node* const row : app.rows())
                out.push_back(app.cell(*row));
            return out;
        };
        const auto remove = [&] {
            const size_t left = files.size() - picks.count();
            std::erase_if(files, [](const t_file& file) { return picks.has((int)(&file - files.data())); });
            picks.clear();
            app.settle();
            return files.size() == left;
        };
        if (*by)
            app.click(column(by));
        app.wheel(app.first(), -5.f);
        const std::string where = *by ? ", also when they're sorted" : "";
        std::vector<std::string> before = names();
        app.click(before[3]);
        app.click_with(keys::shift, before[5]);
        bool ok = remove() && app.focused() == before[6];
        std::vector<std::string> after = names();
        check(ok && std::equal(before.begin(), before.begin() + 3, after.begin()) && after[3] == before[6], ("when the picked ones are deleted the next one takes their place, and the others stay where they are" + where).c_str());
        before = after;
        app.click(before[5]);
        app.click_with(keys::shift, before[2]);
        ok = remove() && app.focused() == before[6];
        after = names();
        check(ok && after[0] == before[0] && after[2] == before[6], ("whichever of them the keyboard was on" + where).c_str());
        app.press(keys::down);
        check(app.focused() == after[3], ("it goes on from there" + where).c_str());
        app.press(keys::end);
        app.press(keys::up, { keys::shift });
        app.press(keys::up, { keys::shift });
        before = names();
        ok = picks.count() == 3 && remove() && app.focused() == before[before.size() - 4];
        check(ok && app.last() == before[before.size() - 4], ("from the last ones it goes to the one before them" + where).c_str());
    }
}

static void come_and_go() { // while they're sorted and searched, with so many that reading them all again takes hundreds of frames
    for (const bool sorted : { false, true })
        for (const char* const words : { "", "odd" }) {
            if (!sorted && !*words)
                continue;
            start(30000);
            for (size_t i = 0; i < files.size(); i++) {
                files[i].size = (double)(i * 7919 % 30011);
                files[i].name += i % 3 ? "" : " odd";
            }
            options.picked = &picks, options.find = words;
            t_page app([] {
                window::begin("page", t_vec2(0.f, 0.f), ui::size);
                result = widgets::table("Files", files, { { "Name", [](const t_file& file) -> const std::string& { asked++; return file.name; }, { .key = true } }, { "Size", &t_file::size } }, options);
                window::end();
            });
            if (sorted)
                app.click(column("Size"));
            app.wheel(app.first(), -300.f);
            app.click(app.first());
            const std::string first = files[(size_t)larger(picks.last(), 0)].name;
            const auto says = [&](bool ok, std::string what) { check(ok, (what + (sorted ? *words ? ", sorted and searched" : ", sorted" : ", searched")).c_str()); };
            const auto right = [&] { // what shows is what a plain way to do it says
                std::vector<const t_file*> all;
                for (const t_file& file : files)
                    if (file.name.find(words) != std::string::npos)
                        all.push_back(&file);
                if (sorted)
                    std::sort(all.begin(), all.end(), [](const t_file* a, const t_file* b) { return a->size > b->size; });
                const auto rows = app.rows();
                bool same = rows.size() > 10 && result.count == (int)all.size();
                for (const accessibility::t_node* const row : rows)
                    same &= row->position <= (int)all.size() && app.cell(*row) == all[(size_t)row->position - 1]->name;
                return same;
            };
            auto one = [next = 0]() mutable { next++; return t_file{ "New odd " + std::to_string(next), next * 311 % 30011 + 0.5 }; };
            const float reads = std::exchange(widgets::table_reads, 0.f);
            const auto at = [&](const std::string& name) { return std::find_if(files.begin(), files.end(), [&](const t_file& file) { return file.name == name; }); };
            files.erase(at(app.cell(*app.rows()[3])));
            app.frames(2);
            says(right(), "without one of them the others are right at once");
            for (int i = 0; i < 500; i++)
                files.erase(files.begin() + (size_t)i * 50);
            app.frames(2);
            says(right(), "without hundreds of them, too");
            files.insert(files.begin(), one());
            app.frames(2);
            says(right(), "one that comes in front of them goes where it belongs");
            for (int i = 0; i < 400; i++)
                files.insert(files.begin() + (i < 100 ? i * 211 : 9000), one());
            app.frames(6);
            says(right(), "so do hundreds in between");
            bool all = true;
            for (int i = 0; i < 40; i++) {
                files.erase(files.begin());
                files.push_back(one());
                app.frames(1);
                all &= i == 0 || result.count > 0;
            }
            app.frames(1);
            says(all && right(), "or when one goes and one comes in every frame");
            std::swap(files[20], files.back());
            files.pop_back();
            app.frames(2);
            says(right(), "or the last one takes the place of one that's gone");
            const std::string name = files[(size_t)picks.last() >= files.size() ? 0 : (size_t)picks.last()].name;
            says(picks.count() == 1 && name == first && app.has(first), "the picked one stays picked, and stays in view");
            std::reverse(files.begin(), files.end());
            app.frames(2);
            says(right() && picks.count() == 1 && files[(size_t)picks.last()].name == first && app.has(first), "even when the app turns all of them around");
            widgets::table_reads = reads;

            app.press("Ctrl+A");
            const int before = picks.count();
            files.erase(files.begin() + 200, files.begin() + 203);
            files.insert(files.begin(), one());
            app.settle();
            says(before > 9000 && picks.count() >= before - 3 && picks.count() <= before && !picks.has(0) && right(), "also when all of them are");
            picks.clear();

            options.version = 1;
            app.settle();
            asked = 0;
            files.erase(files.begin() + 100);
            app.frames(2);
            says(right() && asked < 10000, "with a version not many are looked at");
            app.settle();
            app.wait(1.0);
            asked = 0;
            app.frames(2);
            says(asked < 1000, "and after that none but the ones that show");
        }
}

static uint32_t dice = 1;
static int roll(int sides) { return (int)((dice = dice * 1664525u + 1013904223u) >> 16) % sides; }

static void other_ones_all_the_time() { // come, go, move and change, compared with a plain way to sort and search
    std::string mistake;
    const float reads = widgets::table_reads;
    for (int round = 0; round < 16 && mistake.empty(); round++) {
        dice = 500 + round;
        start(0);
        static const char* const orders[] = { "", "\"Size\" down", "\"Size\" up", "\"Name\" up" }, * const words[] = { "", "odd", "1", "file" };
        const bool many = round == 15; // another thread sorts them
        int next = 0;
        const auto another = [&] { return t_file{ "File " + std::to_string(next++) + (roll(3) ? "" : " odd"), (double)roll(round % 2 ? 20 : 30000) }; };
        for (int i = many ? 6000 : roll(400); i > 0; i--)
            files.push_back(another());
        columns = orders[many ? 3 : round % 4], find = words[round / 4];
        options = { .picked = &picks, .columns = &columns, .version = round % 3 == 0 };
        t_page app([] {
            options.find = find;
            page_with_key();
        });
        widgets::table_reads = round % 4 < 2 ? reads : 0.f;
        std::vector<std::string> names; // of the picked ones
        for (int step = 0; step < (many ? 40 : 120) && mistake.empty(); step++) {
            const int what = roll(16), count = (int)files.size(), one = roll(count + 1);
            int frames = 2 + count / 1000; // that many are looked at in one
            bool others = what != 13;
            if (what < 2) // some come, some go
                for (int i = roll(20); i >= 0; i--)
                    files.insert(files.begin() + roll((int)files.size() + 1), another());
            else if (what < 4)
                for (int i = roll(20); i >= 0 && !files.empty(); i--)
                    files.erase(files.begin() + roll((int)files.size()));
            else if (what == 4) // as many of them
                for (int i = roll(30); i > 0 && !files.empty(); i--) {
                    files.erase(files.begin());
                    files.push_back(another());
                }
            else if (what == 5)
                files.erase(files.begin() + one, files.begin() + one + roll(count - one + 1));
            else if (one == count)
                others = false;
            else if (what == 6) { // the last one comes in its place
                files[one] = files.back();
                files.pop_back();
            }
            else if (what == 7) // it goes somewhere else
                std::rotate(files.begin() + smaller(one, count / 2), files.begin() + one, files.begin() + one + 1);
            else if (what == 8)
                std::swap(files[one], files[roll(count)]);
            else if (what == 9 && roll(8) == 0)
                std::reverse(files.begin(), files.end());
            else if (what == 10)
                files[one] = another();
            else if (what == 11)
                files[one].size = roll(30000);
            else if (what == 12 && roll(8) == 0) {
                for (t_file& file : files)
                    file.size = roll(100);
                frames += 10 + count / 100; // all of them are read again
            }
            else if (what == 13) {
                picks.clear(), names.clear();
                for (const int row : { one, roll(count), roll(count) })
                    picks.set(row);
                for (const int row : picks.all())
                    names.push_back(files[row].name);
            }
            else if (what == 14 && roll(8) == 0) {
                columns = orders[roll(4)], find = words[roll(4)];
                frames += 10 + count / 50;
            }
            if (others && options.version != 0)
                options.version++;
            app.frames(many ? 60 : frames);

            std::vector<const t_file*> all;
            for (const t_file& file : files)
                if (find.empty() || find == "file" || file.name.find(find) != file.name.npos || std::to_string((int)file.size).find(find) != std::string::npos)
                    all.push_back(&file);
            const bool by_size = columns.find("\"Size\" down") != columns.npos || columns.find("\"Size\" up") != columns.npos, down = columns.find("down") != columns.npos, by_name = columns.find("\"Name\" up") != columns.npos;
            if (by_size || by_name)
                std::sort(all.begin(), all.end(), [&](const t_file* a, const t_file* b) { return by_name ? std::stoi(a->name.substr(5)) < std::stoi(b->name.substr(5)) : down ? b->size < a->size : a->size < b->size; });
            bool right = result.count == (int)all.size();
            for (const accessibility::t_node* const row : app.rows()) {
                const t_file* const wanted = row->position <= (int)all.size() ? all[(size_t)row->position - 1] : nullptr;
                right &= wanted && (by_size ? std::stod(row->name.substr(row->name.find(", ") + 2)) == wanted->size : app.cell(*row) == wanted->name); // those of the same size can be in any order
            }
            std::erase_if(names, [](const std::string& name) { return std::none_of(files.begin(), files.end(), [&](const t_file& file) { return file.name == name; }); });
            for (const std::string& name : names)
                right &= std::any_of(files.begin(), files.end(), [&](const t_file& file) { return file.name == name && picks.has((int)(&file - files.data())); });
            if (!right || picks.count() != (int)names.size())
                mistake = "round " + std::to_string(round) + " step " + std::to_string(step) + ", what " + std::to_string(what);
        }
    }
    widgets::table_reads = reads;
    if (!check(mistake.empty(), "whatever the app does with its rows, the right ones show and stay picked"))
        printf("%s\n", mistake.c_str());
}

static void only_what_changed() { // is read and sorted in
    start(20000);
    options.version = 1;
    t_page app;
    app.click(column("Name"));
    app.wait(1.0);
    const float reads = std::exchange(widgets::table_reads, 0.f); // reading all of them takes hundreds of frames
    files[15000].name = "A file";
    options.version = 2;
    app.frames(8);
    check(app.first() == "A file", "one that changed goes where it belongs without all of them being sorted again");
    widgets::table_reads = reads;

    start(3000);
    for (size_t i = 0; i < files.size(); i++)
        files[i].size = (double)(i % 3);
    options.columns = &columns;
    t_page both(page_with_key);
    widgets::table_reads = 0.f;
    columns = "\"Name\" down";
    both.frames(5);
    columns = "\"Size\" up";
    both.settle();
    const auto rows = both.rows();
    check(rows.size() > 2 && both.cell(*rows[0]) == "File 2997" && both.cell(*rows[1]) == "File 2994", "sorted by a second column before the first one is done, the same ones still stay in its order");
    widgets::table_reads = reads;

    start(3000);
    options.find = "file";
    t_page found;
    found.click(column("Shared"));
    const std::string third = found.cell(*found.rows()[2]);
    files[std::stoi(third.substr(5))].changed = 12345;
    found.frames(4);
    check(found.rows()[2]->name.find(third + ",") == 0 && found.rows()[2]->name.find("12345") != std::string::npos, "one with something else in it stays where it is when that's not what they're sorted by");
}

static int pressed = -1;
static void with_widgets() { // in the cells
    start(500);
    pressed = -1;
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        widgets::button("Before");
        result = widgets::table("Files", files, {
            { "Name", &t_file::name },
            { "Shared", [](t_file& file) { widgets::toggle("##shared", &file.shared); }, { .by = &t_file::shared, .width = layout::fixed(100.f) } },
            { "Open", [](t_file& file) {
                if (widgets::button("Open"))
                    pressed = (int)(&file - files.data());
            }, { .width = layout::fixed(100.f), .sorts = false } },
        }, { .picked = &picked, .height = -60.f });
        widgets::button("After");
        window::end();
    });
    const auto shared = [&](int row) { // the switch in that one
        const accessibility::t_node* found = nullptr;
        const auto rows = app.rows();
        app.use([&] {
            const accessibility::t_tree& tree = accessibility::tree();
            for (const accessibility::t_node* const at : rows)
                if (app.cell(*at) == "File " + std::to_string(row))
                    for (int i = at->first; i >= 0; i = tree.nodes[i].next)
                        for (int k = tree.nodes[i].first; k >= 0; k = tree.nodes[k].next)
                            found = tree.nodes[k].role == e_role::toggle ? &tree.nodes[k] : found;
        });
        return found;
    };
    const auto on_it = [&](int row) { return shared(row) && shared(row)->state & accessibility::state_focused; };
    check(shared(3) && shared(3)->state & accessibility::state_on && !(shared(4)->state & accessibility::state_on), "a column can have widgets");
    check(app.rows()[3]->name == "File 3" && shared(3)->name == "Shared", "one without a name is called like the column");
    app.click(shared(4)->shown.center());
    check(files[4].shared && picked == -1, "a click goes to them and doesn't pick the row");
    app.press(keys::down);
    check(on_it(5) && picked == -1, "down goes to the same one in the next row");
    app.press(keys::space);
    check(files[5].shared && !files[7].shared, "where the keyboard uses it");
    app.press(keys::tab);
    app.press(keys::enter);
    check(pressed == 5, "tab goes to the next one in the row");
    app.press(keys::tab, { keys::shift });
    app.press(keys::tab, { keys::shift });
    check(app.focused() == "File 5", "and back to the row itself");
    app.press(keys::down);
    check(picked == 6, "from where they pick again");
    for (int i = 0; i < 3; i++)
        app.press(keys::tab);
    check((app.find("After")->state & accessibility::state_focused) != 0, "there's one row that tab stops at, behind it is what's after the table");
    app.press(keys::tab, { keys::shift });
    app.press(keys::up);
    app.press(keys::enter);
    check(pressed == 5, "up goes to the one in the row before");
    app.click(column("Open"));
    check(app.first() == "File 0" && app.value(column("Open")).empty(), "a column that can't be sorted isn't");
    app.click(column("Shared"));
    check(shared(0) && app.first() == "File 0" && files[atoi(app.last().c_str() + 5)].shared, "one with widgets is by what the app says it stands for");
    const t_vec2 where = shared(0)->shown.center();
    app.click(where);
    check(!files[0].shared && shared(0) && shared(0)->shown.contains(where) && app.cell(*app.rows()[1]) == "File 1", "when that changes it goes to the others that are like it, and stays under the mouse");
}

static void copying() {
    start(20);
    options.picked = &picks;
    files[1].name = "With\ttabs\nand lines";
    t_page app;
    app.click("File 0");
    app.click_with(keys::shift, "File 3");
    app.press("Ctrl+C");
    std::string copied;
    app.use([&] { copied = platform::clipboard(); });
    check(copied == "File 0\t0.0 MB\t0\tTRUE\nWith tabs and lines\t85.6 MB\t104729\tFALSE\nFile 2\t70.3 MB\t209458\tFALSE\nFile 3\t55.0 MB\t314187\tTRUE", "ctrl+c copies the picked rows the way spreadsheets take them");
}

static void menus_and_tooltips() {
    start(300);
    files[3].name = "A name that's a lot longer than there's room for in this column, so its end isn't there";
    static int about, chosen;
    about = chosen = -1;
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        result = widgets::table("Files", files, { { "Name", &t_file::name, { .width = layout::fixed(200.f) } }, { "How large they are", &t_file::size, { .width = layout::fixed(80.f) } } }, options);
        if (menu::context("rows")) {
            about = picked;
            if (menu::item("Delete"))
                chosen = picked;
            menu::end();
        }
        window::end();
    });
    app.right_click("File 7");
    check(picked == 7 && about == 7 && app.has({ "Delete", e_role::menu_item }), "a menu after the table is about the row that was clicked");
    app.click({ "Delete", e_role::menu_item });
    check(chosen == 7 && picked == 7, "which stays picked");
    app.click(app.last());
    const float top = app.rows().back()->rect.min.y;
    app.press(keys::menu);
    check(app.has({ "Delete", e_role::menu_item }) && fabsf(app.find({ "Delete", e_role::menu_item })->rect.center().y - top) < 150.f, "the keyboard opens it at its row");
    app.press(keys::escape);
    const auto tip = [&](const testing::t_what& on) { // whether one shows there
        app.hover(on);
        app.wait(1.0);
        bool out = false;
        app.use([&] { out = core::find(hash("##tooltip")) && core::find(hash("##tooltip"))->frame == core::frame(); });
        return out;
    };
    check(tip(files[3].name) && !tip("File 4") && tip(column("How large they are")), "a text or a name without the room for it shows all of it under the mouse");
    check(app.rows()[3]->name.starts_with(files[3].name), "readers get it anyway");

    options.picked = &picks;
    app.click("File 5");
    app.click_with(keys::control, "File 9");
    app.right_click("File 9");
    check(picks.count() == 2, "with a right click on one of many that are picked they stay");
    app.press(keys::escape);
    app.right_click("File 11");
    check(picks.all() == std::vector<int>({ 11 }), "on another one it's that one");
}

static void sideways() {
    start(100);
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        result = widgets::table("Files", files, {
            { "Name", &t_file::name, { .width = layout::fixed(500.f) } },
            { "Size", &t_file::size, { .width = layout::fixed(500.f) } },
            { "Changed", &t_file::changed, { .width = layout::fixed(500.f) } },
        }, options);
        window::end();
    });
    const auto name = [&] { return app.find({ app.first(), e_role::cell })->rect.min.x; }; // where the first column begins
    const float start = name(), forward = from_the_right ? 1.f : -1.f;
    check(app.rows()[0]->name == "File 0, 0, 0", "columns that are out of view are read out loud too");
    app.hover("File 5");
    app.use([&] { input::add_wheel(0.f, forward); });
    app.settle();
    check((name() - start) * forward > 30.f, "columns that are wider than there's room for scroll to the side");
    app.use([&] { input::add_wheel(0.f, forward * -5.f); });
    app.settle();
    check(name() == start, "back to where they begin");
    app.hold(keys::shift);
    app.wheel("File 5", -1.f);
    app.hold(keys::shift, false);
    check((name() - start) * forward > 30.f && app.first() == "File 0", "with shift the wheel does that too");
    t_page narrow;
    narrow.hold(keys::shift);
    narrow.wheel("File 5", -1.f);
    narrow.hold(keys::shift, false);
    check(narrow.first() != "File 0", "but goes down where there's nothing at the side");
    app.click(app.rows()[0]->shown.center());
    for (int i = 0; i < 30; i++)
        app.press(from_the_right ? keys::left : keys::right);
    const float end = app.find(column("Changed"))->rect.max.x;
    check(from_the_right ? app.find(column("Changed"))->rect.min.x > -1.f : end < 800.f, "so do the arrows, up to the last one");
    app.click(column("Changed"));
    app.press(keys::tab);
    for (int i = 0; i < 2; i++)
        app.press(from_the_right ? keys::right : keys::left);
    check(name() == start, "the keyboard brings a name into view");
    app.click(t_vec2(from_the_right ? 30.f : 770.f, 597.f));
    check(name() != start, "a click on the bar goes there");
}

static void dragged_out_of_view() { // the name of a column, to where the others are that don't show
    start(50);
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        result = widgets::table("Files", files, {
            { "Name", &t_file::name, { .width = layout::fixed(300.f) } },
            { "Size", &t_file::size, { .width = layout::fixed(300.f) } },
            { "Changed", &t_file::changed, { .width = layout::fixed(300.f) } },
            { "Shared", &t_file::shared, { .width = layout::fixed(300.f) } },
        }, options);
        window::end();
    });
    const auto shows = [&](const char* name) { return !(app.find(column(name))->state & accessibility::state_hidden); };
    const bool before = shows("Shared");
    const t_vec2 from = app.find(column("Name"))->rect.center();
    app.use([&] { input::add_mouse_pos(from); });
    app.frames(3);
    app.use([] { input::add_mouse_button(0, true); });
    app.frames(2);
    app.use([&] { input::add_mouse_pos({ from_the_right ? -30.f : 830.f, from.y }); });
    app.wait(3.0);
    const bool there = shows("Shared") && !before;
    app.use([] { input::add_mouse_button(0, false); });
    app.settle();
    check(there && app.rows()[1]->name.ends_with(", File 1"), "a name that's dragged past the edge gets to the columns that are out of view");
}

static void told_by_the_app() { // that something in its rows changed
    start(20000);
    options.version = 1;
    t_page app;
    app.click(column("Name"));
    files[15000].name = "A file";
    asked = 0;
    app.wait(1.0);
    check(app.first() == "File 0" && asked < 60 * 100, "with a version nobody looks for changes in the rows");
    options.version = 2;
    app.settle();
    check(app.first() == "A file", "with another one they're read again");
}

static void out_of_sight() { // for a while
    start(20000);
    options.version = 1; // so nobody looks for changes in them
    static bool shows;
    shows = true;
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        widgets::button("Something else");
        if (shows)
            widgets::table("Files", files, { { "Name", [](const t_file& file) -> const std::string& { asked++; return file.name; } } }, options);
        window::end();
    });
    app.click(column("Name"));
    app.click(column("Name"));
    app.wheel(app.first(), -20.f);
    app.click(app.rows()[3]->shown.center());
    const std::string first = app.first();
    const auto away = [&](double seconds) { // how often it asked for a name when it was back
        shows = false;
        app.wait(seconds);
        shows = true;
        asked = 0;
        app.settle();
        return asked;
    };
    const int soon = away(5.0);
    const bool same = app.first() == first;
    const int late = away(70.0);
    check(same && late - soon > 15000, "what's known about the rows of a table that isn't there anymore doesn't take up memory forever");
    check(app.first() == first && app.rows()[3]->state & accessibility::state_picked && app.value(column("Name")) == "Descending", "it comes back the way it was");
}

static void sorted_by_the_app() {
    start(100);
    static widgets::t_table_order order;
    order = { 1, true };
    options.order = &order;
    options.columns = &columns;
    int times = 0;
    static int ordered;
    ordered = 0;
    t_page app([] {
        page();
        ordered += !core::trial && result.ordered;
    });
    check(app.value(column("Size")) == "Descending" && app.first() == "File 0" && ordered <= 1, "an app that sorts by itself says what by");
    times = ordered;
    app.click(column("Name"));
    check(order.column == 0 && !order.down && ordered == times + 1 && app.first() == "File 0", "and is told what the user wants");
    app.click(column("Name"));
    check(order.column == 0 && order.down && ordered == times + 2, "the other way around");
    app.click(column("Name"));
    check(order.column == -1 && ordered == times + 3, "or not at all");
}

static void how_tall() {
    start(100);
    static float took;
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        const float top = core::cursor().y;
        result = widgets::table("Files", files, { { "Name", &t_file::name }, { "Size", &t_file::size } }, options);
        took = core::cursor().y - top - style::general::spacing.y;
        widgets::button("After it");
        window::end();
    });
    options.max_rows = 5;
    app.settle();
    const float row = app.rows()[0]->rect.height();
    check(app.rows().size() == 5 && took == row * 6.f, "it can be as tall as so many rows");
    files.resize(3);
    app.settle();
    check(app.rows().size() == 3 && took == row * 4.f, "or less when there aren't as many");
    options.max_rows = 0, options.height = 200.f;
    app.settle();
    check(took == 200.f, "or have a height");
    options.height = -100.f;
    app.settle();
    check(app.find("After it")->rect.max.y <= 600.f && took > 400.f, "or go down up to that far from the end");
    files = some_files(100);
    options.height = 0.f, options.row_height = 50.f;
    app.settle();
    check(app.rows()[0]->rect.height() == 50.f, "rows can have another height");

    options.row_height = 0.f, options.follow = true, options.height = 300.f;
    app.wheel("File 5", -100.f);
    check(app.last() == "File 99", "at the end");
    for (int i = 100; i < 130; i++)
        files.push_back({ "File " + std::to_string(i) });
    app.settle();
    check(app.last() == "File 129", "it can stay there when rows are added");
    app.wheel(app.last(), 3.f);
    const std::string first = app.first();
    files.push_back({ "File 130" });
    app.settle();
    check(app.first() == first, "but not when the user went up");
}

static void told_to_readers() {
    start(100);
    options.picked = &picks;
    t_page app;
    const auto tell = [&](const testing::t_what& what, accessibility::e_action action) {
        const t_id id = app.find(what)->id;
        app.use([&] { accessibility::perform({ .what = action, .id = id }); });
        app.settle();
    };
    tell({ app.rows()[4]->name, e_role::table_row }, accessibility::e_action::press);
    check(picks.all() == std::vector<int>({ 4 }), "a reader can pick a row");
    tell(column("Size"), accessibility::e_action::press);
    check(app.value(column("Size")) == "Descending", "and sort by a column");
    const accessibility::t_node& row = *app.rows()[0];
    std::vector<std::string> cells, about;
    app.use([&] {
        const accessibility::t_tree& tree = accessibility::tree();
        for (int i = row.first; i >= 0; i = tree.nodes[i].next)
            cells.push_back(tree.nodes[i].name), about.push_back(tree.nodes[i].help);
    });
    check(cells.size() == 4 && cells[1].ends_with(" MB") && about == std::vector<std::string>({ "Name", "Size", "Changed", "Shared" }), "each cell says what column it's in");

    // several can be picked, one after the other
    const std::string other = app.rows()[5]->name;
    const int size = picks.count();
    tell({ other, e_role::table_row }, accessibility::e_action::pick_more);
    check(size == 1 && picks.count() == 2 && app.on({ other, e_role::table_row }), "another row is picked along with it");
    tell({ other, e_role::table_row }, accessibility::e_action::pick_more);
    check(picks.count() == 1 && !app.on({ other, e_role::table_row }), "and not anymore");
    tell({ other, e_role::table_row }, accessibility::e_action::press);
    check(picks.count() == 1 && app.on({ other, e_role::table_row }), "or instead of it");
}

static void places_for_readers() { // which one of all the rows and columns something is in
    start(1000);
    options.picked = &picks;
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        result = widgets::table("Files", files, {
            { "Name", &t_file::name },
            { "Size", &t_file::size },
            { "Shared", [](t_file& file) { widgets::toggle("##shared", &file.shared); } },
        }, options);
        window::end();
    });
    app.wheel("File 3", -3.f);
    app.use([] {
        const accessibility::t_tree& tree = accessibility::tree();
        const accessibility::t_node* table = nullptr;
        for (int i = 0; i < tree.count; i++)
            table = tree.nodes[i].role == e_role::table ? &tree.nodes[i] : table;
        check(table && table->state & accessibility::state_many && accessibility::columns_of(tree, *table) == 3, "the table says how many columns it has, and that several rows can be picked");
        bool right = table != nullptr, in_it = false;
        int seen = 0;
        for (int i = 0; i < tree.count && table; i++) {
            const accessibility::t_node& node = tree.nodes[i];
            const accessibility::t_in_table place = accessibility::in_table(tree, node);
            if (node.role == e_role::cell) {
                const std::string file = "File " + std::to_string(place.at_row);
                right &= place.table == table && place.cell == &node && place.row->position == place.at_row + 1 && place.row->name.starts_with(file) && (place.at_column > 0 || node.name == file);
                right &= accessibility::cell_of(tree, *table, place.at_row, place.at_column) == &node && accessibility::row_of(tree, *table, place.at_row) == place.row;
                right &= place.column && place.column == accessibility::column_of(tree, *table, place.at_column) && place.column->name == node.help;
                seen++;
            }
            else if (node.role == e_role::column)
                right &= place.table == table && !place.row && !place.cell && place.column == &node && place.at_row == -1 && node.name == (place.at_column == 0 ? "Name" : place.at_column == 1 ? "Size" : "Shared");
            else if (node.role == e_role::toggle)
                in_it = place.cell && place.at_column == 2 && accessibility::cell_of(tree, *table, place.at_row, 2) == place.cell;
            else if (node.role == e_role::window)
                right &= !place.table;
        }
        check(right && seen > 30, "each cell says which row and column it's in, and is found there");
        check(in_it, "so does what's in one");
        const auto none = [&](int row, int column) { return !accessibility::cell_of(tree, *table, row, column); };
        check(table && none(-1, 0) && none(0, 0) && none(1000, 0) && none(20, -1) && none(20, 3) && !accessibility::column_of(tree, *table, 3) && !accessibility::column_of(tree, *table, -1), "a row that doesn't show has no cells there");
    });
}

static void out_of_view_for_readers() {
    start(100);
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        result = widgets::table("Files", files, {
            { "Name", &t_file::name, { .width = layout::fixed(600.f) } },
            { "Size", &t_file::size, { .width = layout::fixed(600.f) } },
            { "Changed", &t_file::changed, { .width = layout::fixed(600.f) } },
            { "Shared", [](t_file& file) { widgets::toggle("##shared", &file.shared); }, { .width = layout::fixed(600.f) } },
        }, options);
        window::end();
    });
    const auto tell = [&](t_id id, accessibility::e_action action) {
        app.use([&] { accessibility::perform({ .what = action, .id = id }); });
        app.wait(1.5);
    };
    const auto hidden = [&](const char* name) { return (app.find(column(name))->state & accessibility::state_hidden) != 0; };
    check(!hidden("Name") && hidden("Changed") && hidden("Shared"), "the names of columns out of view are there for a reader");
    tell(app.find(column("Changed"))->id, accessibility::e_action::press);
    check(!hidden("Changed") && app.value(column("Changed")) == "Descending" && app.first() != "File 0", "one that's pressed comes into view and sorts");
    tell(app.find(column("Name"))->id, accessibility::e_action::show);
    check(!hidden("Name") && hidden("Changed"), "or only comes into view");
    t_id toggle = 0;
    int row = -1;
    app.use([&] {
        const accessibility::t_tree& tree = accessibility::tree();
        for (int i = 0; i < tree.count; i++)
            if (const accessibility::t_node& node = tree.nodes[i]; node.role == e_role::toggle && accessibility::in_table(tree, node).at_row == 2)
                toggle = node.id, row = std::stoi(accessibility::in_table(tree, node).row->name.substr(5));
    });
    const bool before = row >= 0 && files[(size_t)row].shared;
    tell(toggle, accessibility::e_action::press);
    check(row >= 0 && files[(size_t)row].shared != before && !hidden("Shared") && hidden("Name"), "so does a widget in a cell");

    app.click(app.rows()[1]->shown.center());
    const std::string left = app.focused();
    app.press(keys::end);
    int still = 0;
    app.use([&] {
        for (int i = 0; i < accessibility::tree().count; i++)
            still += accessibility::tree().nodes[i].role == e_role::table_row && accessibility::tree().nodes[i].name.starts_with(left + ",");
    });
    check(!left.empty() && app.focused() != left && still == 1, "the row that the keyboard just left is still there, readers look back at it");
}

// anything at all, compared with a plain way to sort and search

static void wild() {
    static std::string words;
    static bool with_key;
    static int wrong;
    static std::vector<std::string> mistakes;
    const auto page = [] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        widgets::text_box("Find", &words);
        options.find = words;
        result = widgets::table("Files", files, {
            { "Name", &t_file::name, { .key = with_key } },
            { "Size", &t_file::size, { .digits = 1 } },
            { "Changed", &t_file::changed, { .by = &t_file::changed, .width = layout::fixed(300.f) } },
            { "Shared", [](t_file& file) { widgets::toggle("##shared", &file.shared); }, { .by = &t_file::shared } },
        }, options);
        if (menu::context("rows")) {
            menu::item("One");
            menu::end();
        }
        window::end();
        const int count = (int)files.size();
        if ((options.picked.one && *options.picked.one >= count) || (options.picked.many && picks.last() >= count) || result.opened >= count)
            wrong++;
    };
    static const char* const some_words[] = { "", "", "file", "1", "file 2", "yes", "44", "zzz" };
    mistakes.clear();
    const float reads = widgets::table_reads;
    for (int round = 0; round < 12; round++) {
        dice = 77 + round;
        widgets::table_reads = round % 4 < 2 ? reads : 0.f; // it takes several frames then
        int next = 0;
        const auto another = [&] { return t_file{ (roll(4) ? "File " : "file ") + std::to_string(next++), roll(300) / 10.0, roll(50), roll(2) == 0 }; };
        files.clear(), words.clear(), columns.clear();
        for (int i = roll(400); i > 0; i--)
            files.push_back(another());
        with_key = round % 3 != 0;
        picked = -1, picks.clear(), wrong = 0;
        options = { .picked = round % 2 ? widgets::t_table_picks(&picked) : widgets::t_table_picks(&picks), .columns = &columns, .follow = round % 5 == 4 };
        if (round % 4 == 3)
            options.max_rows = 8;
        t_page app(page);
        for (int step = 0; step < 400; step++) {
            const int what = roll(20);
            const int count = (int)files.size();
            if (what == 0)
                files.insert(files.begin() + roll(count + 1), another());
            else if (what == 1 && count > 0)
                files.erase(files.begin() + roll(count));
            else if (what == 2 && roll(6) == 0)
                files.clear();
            else if (what == 3 && count > 1)
                std::swap(files[roll(count)], files[roll(count)]);
            else if (what == 4 && count > 0)
                files[roll(count)] = another();
            else if (what == 5)
                for (int i = roll(100); i > 0; i--)
                    files.push_back(another());
            else if (what == 6)
                words = some_words[roll((int)std::size(some_words))];
            else if (what == 7 && count > 0)
                picked = roll(count);
            else if (what == 8 && count > 0)
                files.resize(roll(count));
            app.use([] {
                if (roll(2))
                    input::add_mouse_pos(t_vec2((float)roll(800), (float)roll(roll(3) ? 600 : 90)));
                if (roll(2))
                    input::add_mouse_button(roll(5) == 0, roll(2) == 0);
                if (roll(5) == 0)
                    input::add_wheel((float)(roll(5) - 2), (float)(roll(5) - 2));
                if (roll(3) == 0) {
                    const int all[] = { keys::tab, keys::up, keys::down, keys::left, keys::right, keys::page_down, keys::page_up, keys::home, keys::end, keys::space, keys::enter, keys::escape, 'A', 'C', keys::menu };
                    const int key = all[roll((int)std::size(all))], held = roll(4) == 0 ? keys::control : roll(4) == 0 ? keys::shift : 0;
                    if (held)
                        input::add_key(held, true);
                    input::add_key(key, true);
                    input::add_key(key, false);
                    if (held)
                        input::add_key(held, false);
                }
            });
            app.frames(roll(3));
            if (step % 25 != 24)
                continue;

            app.use([] {
                for (const int button : { 0, 1 })
                    input::add_mouse_button(button, false);
                input::add_mouse_pos(t_vec2(-10.f, -10.f));
            });
            app.press(keys::escape);
            app.settle();
            app.wait(1.0); // with this many every row was looked at by then
            const auto lower = [](std::string text) {
                std::transform(text.begin(), text.end(), text.begin(), [](char c) { return (char)tolower(c); });
                return text;
            };
            const auto finds = [&](const t_file& file) {
                char size[32];
                snprintf(size, sizeof(size), "%.1f", file.size);
                const std::string all = (columns.find("\"Name\"") != columns.npos && columns.find("hidden") != columns.npos) ? "" : lower(file.name) + "\n" + size + "\n" + std::to_string(file.changed);
                std::string text = lower(words) + " ";
                bool has = true;
                for (size_t from = 0, to; (to = text.find(' ', from)) != text.npos; from = to + 1)
                    has &= all.find(text.substr(from, to - from)) != all.npos;
                return has;
            };
            const int found = (int)std::count_if(files.begin(), files.end(), finds);
            if (columns.find("hidden") == columns.npos && result.count != found)
                mistakes.push_back("round " + std::to_string(round) + " step " + std::to_string(step) + ": " + std::to_string(result.count) + " rows for \"" + words + "\" and not " + std::to_string(found));
            const auto rows = app.rows();
            const auto sorted_by = [&](const char* name) { return app.has(column(name)) ? app.value(column(name)) : std::string(); };
            const std::string size = sorted_by("Size"), changed = sorted_by("Changed");
            const auto file_of = [&](const accessibility::t_node& row) -> const t_file* {
                for (const t_file& file : files)
                    if (row.name.find(file.name + ",") != std::string::npos || row.name.ends_with(file.name))
                        return &file;
                return nullptr;
            };
            for (size_t i = 1; i < rows.size(); i++) {
                const t_file* const a = file_of(*rows[i - 1]), * const b = file_of(*rows[i]);
                if (!a || !b || rows[i]->position != rows[i - 1]->position + 1)
                    continue;
                const bool right = size == "Descending" ? a->size >= b->size : size == "Ascending" ? a->size <= b->size : changed == "Descending" ? a->changed >= b->changed : changed == "Ascending" ? a->changed <= b->changed : true;
                if (!right)
                    mistakes.push_back("round " + std::to_string(round) + " step " + std::to_string(step) + ": " + a->name + " comes before " + b->name);
            }
            if (wrong > 0)
                mistakes.push_back("round " + std::to_string(round) + " step " + std::to_string(step) + ": a row that isn't there is picked");
            wrong = 0;
        }
    }
    widgets::table_reads = reads;
    if (!check(mistakes.empty(), "whatever is done with it, the right rows show"))
        for (size_t i = 0; i < smaller(mistakes.size(), (size_t)10); i++)
            printf("%s\n", mistakes[i].c_str());
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    what_is_in_it();
    picking_one();
    picking_many();
    sorting();
    searching();
    from_the_search_box();
    rows_that_vanish();
    its_columns();
    keys_on_the_names();
    rows_that_move();
    deleting();
    come_and_go();
    other_ones_all_the_time();
    only_what_changed();
    with_widgets();
    copying();
    menus_and_tooltips();
    sideways();
    dragged_out_of_view();
    told_by_the_app();
    out_of_sight();
    sorted_by_the_app();
    how_tall();
    told_to_readers();
    places_for_readers();
    out_of_view_for_readers();
    wild();
    return testing::finish();
}
