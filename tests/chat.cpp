#include <ui/testing/testing.h>
#include <cstring>

// what's around an assistant's answers: rows that open (widgets::fold()), cards and questions (widgets::ask()). its texts are in
// markdown.cpp and code.cpp, the box that's written into is in checks.cpp

using namespace celosia;
using testing::check;

static bool from_the_right = false;

struct t_page : testing::t_app {
    t_page(void (*page)()) : t_app(page) {
        use([] { ui::right_to_left = from_the_right; });
        settle();
    }
};

template<class T> static void in_window(const T& items) { // which are in something that scrolls
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    scroll_area::begin("all", core::available());
    items();
    scroll_area::end();
    window::end();
}

static void text_that_fits() {
    const auto fits = [](std::string_view text, float room, bool keep_end = false) { return std::string(render::text::fitting(text, room, nullptr, keep_end)); };
    t_page app([] { in_window([] {}); });
    app.use([&] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size); // for its font
        const auto width = [](const std::string& text) { return render::text::size(text.c_str()).x; };
        const std::string path = "src/render/shapes.cpp", dots = "\xE2\x80\xA6";
        check(fits(path, width(path)) == path && fits(path, 1000.f, true) == path && fits("", 0.f).empty(), "what there's room for stays as it is");
        const std::string start = fits(path, 80.f), end = fits(path, 80.f, true);
        check(start.starts_with("src/r") && start.ends_with(dots) && width(start) <= 80.f && width(path.substr(0, start.size() - 2) + dots) > 80.f, "the start of a text, as much as there's room for");
        check(end.starts_with(dots) && end.ends_with("shapes.cpp") && width(end) <= 80.f, "or its end");
        check(fits("one\ntwo", 1000.f) == "one" + dots, "only its first line");
        check(fits("one two", width("one ") + width(dots)) == "one" + dots, "without a space before the dots");
        check(fits(path, width(dots)) == dots && fits(path, 1.f).empty(), "there may only be room for them, or not even for that");
        bool whole = true;
        for (float room = 0.f; room < 60.f; room += 1.f)
            for (const std::string& part : { fits("\xC3\xA4\xE4\xB8\xAD\xF0\x9F\x98\x80\xC3\xA4\xE4\xB8\xAD", room), fits("\xC3\xA4\xE4\xB8\xAD\xF0\x9F\x98\x80\xC3\xA4\xE4\xB8\xAD", room, true) })
                for (size_t at = 0; at < part.size(); ) {
                    unsigned int c;
                    at += resources::fonts::next(part.data() + at, part.data() + part.size(), &c);
                    whole = whole && c != 0xFFFD;
                }
        check(whole, "characters aren't cut apart");
        window::end();
    });
}

// rows that open

static widgets::t_fold_options options;
static int built = 0, opened = 0;
static bool switched = false;
static float measured = 0.f, took = 0.f;

static void inside() {
    if (!core::measuring())
        built++;
    widgets::toggle("Switch", &switched);
    widgets::text("Something");
}

static void one_row() {
    in_window([] {
        const auto it = [] { opened += widgets::fold("Advanced", options, inside); };
        measured = layout::measure(it).y;
        const float top = core::cursor().y;
        it();
        widgets::tooltip("What it's about");
        took = core::cursor().y - top - style::general::spacing.y;
        widgets::button("After it");
    });
}

static void opening() {
    options = {}, opened = 0, switched = false;
    t_page app(one_row);
    built = 0;
    app.frames(3);
    check(!app.on("Advanced") && built == 0 && !app.has("Switch") && measured == took, "it starts closed, what's in it doesn't run then");
    app.click("Advanced");
    check(app.on("Advanced") && built > 0 && app.has("Something") && opened == 1 && measured == took, "a click opens it");
    app.click("Switch");
    check(switched, "what's in it can be used");
    app.click("Advanced");
    built = 0;
    app.frames(3);
    check(!app.on("Advanced") && built == 0 && !app.has("Switch") && opened == 2, "another one closes it");

    app.press(keys::tab); // only shows its ring, that's where the click left the keyboard
    app.press(keys::enter);
    check(app.on("Advanced"), "enter opens it too");
    app.press(keys::space);
    check(!app.on("Advanced"), "and space closes it");
    app.press(from_the_right ? keys::left : keys::right);
    check(app.on("Advanced"), "so does the arrow to where it points");
    app.press(from_the_right ? keys::left : keys::right);
    check(app.on("Advanced"), "it doesn't close it again");
    app.press(from_the_right ? keys::right : keys::left);
    check(!app.on("Advanced"), "the other one does");

    app.hover("Advanced");
    app.wait(1.0);
    check(app.has("What it's about") || app.find("Advanced")->help == "What it's about", "what comes after it is about the row");
    app.click("Advanced");
    app.hover("Advanced");
    app.wait(1.0);
    check(app.find("Advanced")->help == "What it's about", "also while it's open");

    options.open = true;
    t_page another(one_row);
    check(another.on("Advanced") && another.has("Switch"), "it can start open");
    another.click("Advanced");
    another.wait(10.0);
    check(!another.on("Advanced"), "and is remembered to be closed");

    static bool is_open;
    is_open = false;
    options = { .is_open = &is_open };
    t_page kept(one_row);
    kept.click("Advanced");
    check(is_open && kept.has("Switch"), "an app can keep whether it's open");
    is_open = false;
    kept.settle();
    check(!kept.on("Advanced") && !kept.has("Switch"), "and close it");
}

static void telling() { // readers
    options = { .state = widgets::fold_busy, .about = "ninja check\n&& ls", .value = "2 s" };
    t_page app(one_row);
    const accessibility::t_node* row = app.find("Advanced");
    check(row && row->role == accessibility::e_role::button && row->state & accessibility::state_opens && !(row->state & accessibility::state_open), "readers know that it opens");
    options.state = widgets::fold_failed;
    const auto told = [&](accessibility::e_action what) {
        const t_id id = app.find("Advanced")->id;
        app.use([&] { accessibility::perform({ .what = what, .id = id }); });
        app.settle();
        return app.on("Advanced");
    };
    using accessibility::e_action;
    check(told(e_action::open) && told(e_action::open), "and open it");
    check(!told(e_action::close) && !told(e_action::close), "and close it");
    check(told(e_action::press) && !told(e_action::press), "or press it");
    static std::string help;
    help.clear();
    t_page plain([] {
        in_window([] {
            for (const widgets::e_fold state : { widgets::fold_plain, widgets::fold_busy, widgets::fold_done, widgets::fold_failed })
                widgets::fold(state == widgets::fold_plain ? "Plain" : state == widgets::fold_busy ? "Waits" : state == widgets::fold_done ? "Went well" : "Didn't", { .state = state, .about = "a file", .value = "2 s" }, [] {});
            widgets::fold("Alone", { .state = widgets::fold_done, .value = "3 s" });
        });
    });
    check(plain.find("Plain")->help == "a file, 2 s" && plain.find("Waits")->help == "a file, 2 s, Busy" && plain.find("Went well")->help == "a file, 2 s, Done" && plain.find("Didn't")->help == "a file, 2 s, Failed", "they're told what's in the row, and how it went");
    const accessibility::t_node* const alone = plain.find("Alone, 3 s, Done");
    check(alone && alone->role == accessibility::e_role::text && !(alone->state & accessibility::state_focusable), "a row that doesn't open is a text");
}

static void in_each_other() {
    static bool switches[3];
    t_page app([] {
        in_window([] {
            widgets::fold("Outer", [] {
                widgets::toggle("Switch", &switches[0]);
                widgets::fold("Inner", [] { widgets::toggle("Switch", &switches[1]); });
            });
            widgets::fold("Another", [] { widgets::toggle("Switch", &switches[2]); });
        });
    });
    app.click("Another");
    app.click("Switch");
    app.click("Another");
    app.click("Outer");
    app.click("Inner");
    app.click("Switch"); // the first one
    check(!switches[1] && switches[0] && switches[2], "what's called the same in two of them isn't the same");
    app.click("Outer");
    app.click("Outer");
    check(app.on("Inner"), "one in another one stays open while that's closed");
    int repeated = 0;
    app.use([&] { repeated = core::repeated_ids(); });
    check(repeated == 0, "and has its own names");
}

static void easing() {
    options = {};
    t_page app(one_row);
    accessibility::reduced_motion = accessibility::off;
    app.settle();
    const t_vec2 at = app.find("Advanced")->rect.center();
    const float closed = took;
    app.use([&] { input::add_mouse_pos(at); });
    app.frames(20);
    app.use([&] { input::add_mouse_button(input::left, true); });
    app.frames(1);
    app.use([&] { input::add_mouse_button(input::left, false); });
    float last = closed;
    bool grows = true, as_measured = true, cut = false;
    int frames = 0;
    for (; frames < 200 && (frames < 3 || took != last); frames++) {
        last = took;
        app.frames(1);
        grows = grows && took >= last;
        as_measured = as_measured && took == measured;
        if (const accessibility::t_node* const text = app.find("Something"); text && frames == 3) // it's under the switch
            cut = text->state & accessibility::state_hidden && !(app.find("Switch")->state & accessibility::state_hidden);
    }
    check(grows && frames > 8 && frames < 60 && took > closed + 40.f, "it opens bit by bit");
    check(as_measured, "it's as tall as it was measured all the time");
    check(cut, "what's in it is cut off where it ends");
    app.settle();
    const float open = took;
    app.click("Advanced");
    check(took == closed, "and closes again");
    accessibility::reduced_motion = accessibility::on;
    app.click("Advanced");
    check(took == open, "at once when things shouldn't move");
}

static float inner_height = 0.f;
static int lines = 0;
static void lines_in_it() {
    for (int i = 0; i < lines; i++)
        widgets::text(("line " + std::to_string(i)).c_str());
}
static const char* where(testing::t_app& app, const char* what) { // is it in the window?
    const accessibility::t_node* const node = app.find(what);
    return !node ? "gone" : node->state & accessibility::state_hidden || node->shown.height() < node->rect.height() ? "out" : "in";
}

static void coming_into_view() {
    t_page app([] {
        in_window([] {
            for (int i = 0; i < 30; i++)
                widgets::button(("Button " + std::to_string(i)).c_str());
            widgets::fold("Last", lines_in_it);
        });
    });
    lines = 5;
    app.click("Last");
    check(!strcmp(where(app, "line 4"), "in") && !strcmp(where(app, "Last"), "in"), "what comes out of the last row is scrolled into view");
    app.click("Last");
    lines = 200;
    app.click("Last");
    check(!strcmp(where(app, "Last"), "in") && !strcmp(where(app, "line 10"), "in") && !strcmp(where(app, "Button 29"), "out"), "when there's too much of it the row stays at the top");

    static int count;
    count = 40;
    t_page chat([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        scroll_area::begin("all", core::available());
        widgets::list("Chat", count, [](int i) {
            if (i == 39)
                widgets::fold("Ran it", lines_in_it);
            else
                widgets::text(("message " + std::to_string(i)).c_str());
        }, { .follow = true });
        scroll_area::end();
        window::end();
    });
    check(!strcmp(where(chat, "Ran it"), "in"), "a chat is at its end");
    lines = 5;
    chat.click("Ran it");
    check(!strcmp(where(chat, "Ran it"), "in") && !strcmp(where(chat, "line 4"), "in"), "a short one that's opened there shows");
    count++;
    chat.settle();
    check(!strcmp(where(chat, "message 40"), "in"), "and the chat goes on to follow its end");
    count--;
    chat.settle();
    chat.click("Ran it");
    lines = 200;
    chat.click("Ran it");
    check(!strcmp(where(chat, "Ran it"), "in") && !strcmp(where(chat, "line 10"), "in") && !strcmp(where(chat, "line 199"), "out"), "a long one shows from its start");
    count++;
    chat.settle();
    check(!strcmp(where(chat, "Ran it"), "in"), "and isn't scrolled away by what comes after it");
}

// cards

static void cards() {
    static float beside = 0.f;
    static t_rect around, text;
    t_page app([] {
        in_window([] {
            const auto card = [] {
                widgets::card([] {
                    widgets::text("In a card");
                    if (!core::measuring())
                        text = core::last.rect;
                    widgets::toggle("Switch", &switched);
                });
            };
            measured = layout::measure(card).y;
            const float top = core::cursor().y;
            card();
            took = core::cursor().y - top - style::general::spacing.y;
            layout::row({ layout::grow(), layout::fit(0.f, 300.f) }, [] { beside = core::room().x; }, [] {
                const t_vec2 from = core::cursor();
                widgets::card([] { widgets::paragraph("Short"); });
                if (!core::measuring())
                    around = t_rect(from, t_vec2(from.x + core::room().x, core::cursor().y - style::general::spacing.y));
            });
        });
    });
    switched = false;
    app.click("Switch");
    check(switched && measured == took && took > text.height() * 2.f, "a card is as tall as what's in it");
    check(text.min.x > 0.f && text.min.y > 0.f, "with room around that");
    const accessibility::t_node* const word = app.find("Short");
    float padding = 0.f;
    app.use([&] { padding = whole(style::themes::active.card.padding * style::scale) * 2.f; });
    check(word && around.width() == ceilf(word->rect.width()) + padding && around.height() == word->rect.height() + padding && beside > 500.f, "and as wide as that in a cell that fits it");
}

// questions

static int picked = -1, answers = 0;
static bool asks = false;
static float narrow = 0.f;
static void question() {
    in_window([] {
        widgets::button("Before it");
        if (!asks)
            return;
        layout::row({ layout::fixed(narrow > 0.f ? narrow : 700.f) }, [] {
            const auto it = [] {
                return widgets::ask("Change shapes.cpp?", { "Allow", "Always allow", "Deny" }, [] {
                    widgets::diff("shapes.cpp", "int a;\n", "int b;\n");
                });
            };
            measured = layout::measure(it).y;
            const float top = core::cursor().y;
            if (const int answer = it(); answer >= 0)
                picked = answer, answers++;
            took = core::cursor().y - top - style::general::spacing.y;
        });
    });
}

static void asking() {
    asks = false, picked = -1, answers = 0, narrow = 0.f;
    t_page app(question);
    asks = true;
    app.frames(3);
    check(app.has({ "Change shapes.cpp?", accessibility::e_role::group }) && app.has("Added\nint b;") && app.disabled("Allow"), "it can't be answered right when it comes up");
    const t_vec2 at = app.find("Allow")->rect.center();
    const auto click = [&] { // without waiting for it
        app.use([&] { input::add_mouse_pos(at); });
        app.frames(1);
        app.use([&] { input::add_mouse_button(input::left, true); });
        app.frames(2);
        app.use([&] { input::add_mouse_button(input::left, false); });
        app.frames(2);
    };
    click();
    check(answers == 0, "a click that was meant for something else isn't an answer");
    app.settle();
    check(!app.disabled("Allow") && answers == 0 && measured == took, "half a second later it can");
    click();
    check(answers == 1 && picked == 0, "the answer comes once");
    app.click("Deny");
    check(answers == 2 && picked == 2, "each one has its number");
    app.press(keys::tab); // only shows where it is
    app.press(keys::tab, { keys::shift });
    app.press(keys::enter);
    check(answers == 3 && picked == 1, "they're answered with the keyboard as well");

    const auto top_of = [&](const char* what) { return app.find(what)->rect.min.y; };
    check(top_of("Allow") == top_of("Deny"), "they're next to each other");
    narrow = 190.f;
    app.settle();
    check(top_of("Allow") < top_of("Deny") && measured == took, "and go on in another line when there's no room");
    asks = false;
    app.settle();
    asks = true;
    app.frames(2);
    check(app.disabled("Allow"), "one that comes up again waits again");
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    text_that_fits();
    opening();
    telling();
    in_each_other();
    easing();
    coming_into_view();
    cards();
    asking();
    return testing::finish();
}
