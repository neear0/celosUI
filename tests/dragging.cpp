#include <ui/testing/testing.h>
#include <algorithm>
#include <shaders/across.h>

// dragging things from one widget to another: drags() and takes(), and what's next to the mouse meanwhile

using namespace celosia;
using testing::check;

static bool from_the_right = false;

struct t_song {
    int id;
    bool operator==(const t_song&) const = default;
};
struct t_album { int id; };

static t_vec2 at(float x, float y) { return t_vec2(from_the_right ? 800.f - x : x, y); }

struct t_page : testing::t_app {
    explicit t_page(void (*page)()) : t_app(page) {
        use([] { ui::right_to_left = from_the_right; });
        settle();
    }
    t_rect rect(const testing::t_what& what) {
        const accessibility::t_node* const node = find(what);
        check(node != nullptr, ("there's " + std::string(what.name)).c_str());
        return node ? node->rect : t_rect();
    }
    void mouse(t_vec2 pos) {
        use([pos] { input::add_mouse_pos(pos); });
        frames(2);
    }
    void button(bool down, int which = input::left) {
        use([&] { input::add_mouse_button(which, down); });
        frames(1);
    }
    void pick_up(const testing::t_what& what, t_vec2 by = { 20.f, 20.f }) { // it's held and on its way then
        const t_vec2 at = rect(what).center();
        mouse(at);
        button(true);
        mouse(at + by * 0.5f);
        mouse(at + by);
    }
    void put_down(t_vec2 pos) {
        mouse(pos);
        button(false);
        settle();
    }
};

static std::string text(const std::vector<int>& all) {
    std::string out;
    for (const int one : all)
        out += (out.empty() ? "" : " ") + std::to_string(one);
    return out;
}
static bool is(const std::vector<int>& all, const char* wanted, const char* what, testing::at where = testing::at::current()) {
    const std::string got = text(all);
    return check(got == wanted, (std::string(what) + (got == wanted ? "" : ": it's \"" + got + "\" and not \"" + wanted + "\"")).c_str(), where);
}

// widgets that stand for something

static struct t_library {
    std::vector<int> favorites, page, copies;
    int clicks = 0, albums = 0, on_its_way = -1;
    bool off = false, open = false;
    float loud = 0.5f;
    std::string name = "some text", anything;
} now;

static void library() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    now.on_its_way = -1;
    {
        const widgets::disabled off(now.off);
        for (int i = 0; i < 3; i++) {
            if (widgets::button(("Song " + std::to_string(i)).c_str()))
                now.clicks++;
            if (widgets::drags(t_song{ i }))
                now.on_its_way = i;
        }
    }
    widgets::button("Favorites");
    if (const auto song = widgets::takes<t_song>()) {
        now.favorites.push_back(song->id);
        if (song.copy)
            now.copies.push_back(song->id);
    }
    widgets::button("Albums");
    if (widgets::takes<t_album>())
        now.albums++;
    // a card that goes along when what's in it has no use for the mouse
    widgets::card([] {
        if (widgets::button("Play"))
            now.clicks++;
        widgets::slider_float("Loud", &now.loud, 0.f, 1.f);
        widgets::text_box("Name", &now.name);
        widgets::text("The card");
    });
    if (widgets::drags(t_song{ 7 }))
        now.on_its_way = 7;
    widgets::button("Anything");
    if (const auto song = widgets::takes<t_song>())
        now.anything += "song " + std::to_string(song->id) + ". ";
    if (const auto album = widgets::takes<t_album>())
        now.anything += "album " + std::to_string(album->id) + ". ";
    if (const auto text = widgets::takes<std::string>())
        now.anything += *text + ". ";
    widgets::tooltip("Takes all of them");
    widgets::button("An album");
    widgets::drags(t_album{ 5 });
    widgets::text("Some words");
    widgets::drags("what they say");
    if (widgets::button("Open"))
        now.open = true;
    if (std::exchange(now.open, false))
        menu::open("over");
    if (menu::begin("over")) {
        menu::item("Nothing");
        widgets::button("Song 8");
        widgets::drags(t_song{ 8 });
        widgets::button("In there");
        if (const auto song = widgets::takes<t_song>())
            now.favorites.push_back(song->id);
        menu::end();
    }
    if (const auto song = widgets::takes<t_song>(widgets::takes_inside))
        now.page.push_back(song->id);
    window::end();
}

static void from_one_to_another() {
    now = {};
    t_page app(library);
    app.drag("Song 1", "Favorites");
    is(now.favorites, "1", "what's dragged there arrives, once");
    check(now.clicks == 0 && now.page.empty(), "that's no click, and what's around it doesn't get it too");
    app.click("Song 1");
    check(now.clicks == 1 && now.favorites.size() == 1, "a click is one still");
    app.drag("Song 2", t_vec2(2.f, 2.f));
    check(now.clicks == 2 && now.page.empty(), "so is one that shakes a little");
    app.drag("Song 2", "Albums");
    check(now.albums == 0, "what takes something else doesn't get it");
    is(now.page, "2", "then it's what's around that who does");
    app.drag("Song 0", t_vec2(6.f, 6.f));
    check(now.page.size() == 1 && now.clicks == 2, "let go where it was, nothing happens");

    app.drag("Song 2", "Anything");
    app.drag("An album", "Anything");
    app.drag("Some words", "Anything");
    check(now.anything == "song 2. album 5. what they say. ", ("one can take several kinds: " + now.anything).c_str());
    app.drag("An album", "Favorites");
    check(now.favorites.size() == 1, "others only their own");

    app.pick_up("Song 0");
    check(now.on_its_way == 0, "it knows that it's on its way");
    app.use([] { check(widgets::dragged<t_song>() && widgets::dragged<t_song>()->id == 0 && !widgets::dragged<t_album>(), "and everything else can ask what is"); });
    app.use([] { input::add_key(keys::control, true); });
    app.put_down(app.rect("Favorites").center());
    app.use([] { input::add_key(keys::control, false); });
    app.frames(2);
    is(now.favorites, "1 0", "with ctrl it arrives as well");
    is(now.copies, "0", "and says that ctrl was held");
    check(now.on_its_way == -1, "then nothing is on its way anymore");
    app.use([] { check(!widgets::dragged<t_song>(), "for nobody"); });
}

static void ended() {
    now = {};
    t_page app(library);
    app.pick_up("Song 0");
    app.press(keys::escape);
    check(now.on_its_way == -1, "escape ends it");
    app.put_down(app.rect("Favorites").center());
    check(now.favorites.empty() && now.page.empty() && now.clicks == 0, "and nothing arrives, however it goes on");

    app.pick_up("Song 0");
    app.button(true, input::right);
    app.button(false, input::right);
    check(now.on_its_way == -1, "so does a right click");
    app.put_down(app.rect("Favorites").center());
    check(now.favorites.empty(), "nothing arrives then either");

    app.pick_up("Song 0");
    app.put_down(t_vec2(-50.f, -80.f));
    check(now.favorites.empty() && now.page.empty() && now.on_its_way == -1, "let go outside of the window it's gone");

    app.click("Open");
    app.pick_up("Song 8", t_vec2(-6.f, -6.f));
    check(app.has("In there"), "what's in a popup can be dragged");
    app.press(keys::escape);
    check(app.has("In there"), "escape ends that and leaves the popup open");
    app.button(false);
    app.settle();
    app.drag("Song 8", "In there");
    is(now.favorites, "8", "it takes something there as well");
    app.pick_up("Song 8");
    app.put_down(app.rect("Favorites").center());
    is(now.favorites, "8", "what's under the popup doesn't");
    check(now.page.empty(), "and neither does the window");
}

static void by_what_is_in_it() {
    now = {};
    t_page app(library);
    app.pick_up("Play");
    check(now.on_its_way == 7, "a card can be taken by a button in it");
    app.put_down(app.rect("Favorites").center());
    is(now.favorites, "7", "it arrives");
    check(now.clicks == 0, "the button wasn't clicked");
    app.click("Play");
    check(now.clicks == 1, "it can be, though");
    app.pick_up("The card", t_vec2(20.f, -20.f));
    check(now.on_its_way == 7, "and by a text in it");
    app.button(false);
    app.settle();

    app.drag("Loud", t_vec2(40.f, 30.f));
    check(now.on_its_way == -1 && now.loud != 0.5f, "a slider in it moves instead");
    app.pick_up("Name", t_vec2(-30.f, 12.f));
    check(now.on_its_way == -1, "a text box selects what's in it");
    app.button(false);
    app.settle();

    now.off = true;
    app.settle();
    app.pick_up("Song 0");
    check(now.on_its_way == -1, "what's disabled can't be dragged");
    app.button(false);
    app.settle();
    check(now.page.empty() && now.favorites.size() == 1, "none of that arrived anywhere");
}

static void quickly() { // everything within a few frames, on a computer that's busy
    now = {};
    t_page app(library);
    const t_vec2 from = app.rect("Song 2").center(), to = app.rect("Favorites").center();
    app.mouse(from);
    app.use([&] {
        input::add_mouse_button(input::left, true);
        input::add_mouse_pos(to);
    });
    app.frames(1);
    app.use([] { input::add_mouse_button(input::left, false); });
    app.settle();
    is(now.favorites, "2", "one that's over right away arrives where it was let go");
    check(now.page.empty() && now.clicks == 0, "and nowhere else");
}

// where it goes

static struct t_places {
    std::vector<std::string> took;
} went;

static void took(const char* what, const auto& song) {
    if (song)
        went.took.push_back(std::string(what) + (song.after ? " after" : " before"));
}

static void places() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    widgets::button("Song");
    widgets::drags(t_song{ 1 });
    for (int i = 0; i < 3; i++) { // on them and between them, like folders
        const std::string name = "Folder " + std::to_string(i);
        widgets::button(name.c_str(), t_vec2(200.f, 40.f));
        took(("in " + name).c_str(), widgets::takes<t_song>());
        took(name.c_str(), widgets::takes<t_song>(widgets::takes_between));
    }
    for (int i = 0; i < 3; i++) { // next to each other, without ids
        if (i > 0)
            core::same_line();
        const t_vec2 pos = core::cursor();
        core::layout(t_vec2(60.f, 30.f));
        if (core::add(t_rect(pos, pos + t_vec2(60.f, 30.f)), 0))
            core::drawlist()->fill_rect(pos, pos + t_vec2(60.f, 30.f), rgba(200, 80, 80));
        accessibility::item(accessibility::e_role::image, ("Picture " + std::to_string(i)).c_str());
        took(("Picture " + std::to_string(i)).c_str(), widgets::takes<t_song>(widgets::takes_beside));
    }
    window::end();
}

static void where_it_goes() {
    went = {};
    t_page app(places);
    const auto last = [] { return went.took.empty() ? std::string() : went.took.back(); };
    const auto once = [&](const char* onto, t_vec2 there, const char* wanted, const char* what) {
        went = {};
        app.drag("Song", onto, there);
        check(went.took.size() == 1 && last() == wanted, (std::string(what) + ": it went " + (went.took.empty() ? "nowhere" : last())).c_str());
    };
    once("Folder 1", { 0.5f, 0.1f }, "Folder 1 before", "at its top it goes over it");
    once("Folder 1", { 0.5f, 0.9f }, "Folder 1 after", "at its bottom under it");
    once("Folder 1", { 0.5f, 0.45f }, "in Folder 1 before", "and in the middle in it");
    app.pick_up("Song");
    const t_rect first = app.rect("Folder 0"), second = app.rect("Folder 1");
    went = {};
    app.put_down(t_vec2(first.center().x, (first.max.y + second.min.y) * 0.5f));
    check(went.took.size() == 1 && (last() == "Folder 0 after" || last() == "Folder 1 before"), "in the room between two it goes between them");
    once("Picture 1", { from_the_right ? 0.9f : 0.1f, 0.5f }, "Picture 1 before", "where a line comes from it's before it");
    once("Picture 1", { from_the_right ? 0.1f : 0.9f, 0.5f }, "Picture 1 after", "and where it goes on after it");
}

// what's next to the mouse

static int look = 0; // of what's dragged
static std::string lines = "some\nlines\nthat\nscroll\nin\nit";
static bool behind = false, there = true;

static void pictures() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    core::drawlist()->fill_rect(t_vec2(0.f, 0.f), ui::size, rgba(30, 30, 30));
    std::optional<core::from_left> stays;
    if (look == 8)
        stays.emplace(0.f, 300.f);
    if (there) {
        if (look == 0)
            widgets::button("Thing", t_vec2(160.f, 40.f));
        else if (look == 1)
            layout::row({ layout::fixed(200.f) }, [] { widgets::card([] { widgets::text("A card with a text"); }); });
        else if (look == 7) {
            const style::scoped not_see_through(style::themes::active.card.fill, style::t_tone(t_color(60, 60, 60)));
            layout::row({ layout::fixed(200.f) }, [] {
                widgets::card([] {
                    widgets::text("A form");
                    widgets::text_area("##lines", &lines, 3);
                    scroll_area::begin("area", t_vec2(100.f, 50.f));
                    for (int i = 0; i < 9; i++)
                        widgets::checkbox(("Check " + std::to_string(i)).c_str(), &now.off);
                    scroll_area::end();
                });
            });
        }
        else if (look == 2 || look == 4 || look == 8) { // drawn by the app, with an effect and a shader in it
            const t_vec2 pos = core::cursor(), size(120.f, 50.f);
            core::layout(size);
            if (core::add(t_rect(pos, pos + size), 0)) {
                t_drawlist* const list = core::drawlist();
                list->fill_rect(pos, pos + size, rgba(90, 120, 200), 9.f);
                effects::gradient(list, pos + t_vec2(10.f, 10.f), pos + t_vec2(60.f, 40.f), t_color(255, 0, 0), t_color(0, 0, 255), 6.f);
                if (look != 2)
                    effects::draw(list, pos + t_vec2(65.f, 5.f), pos + t_vec2(115.f, 45.f), shaders::across{}, { .rounding = 5.f });
                render::text::draw(list, pos + t_vec2(12.f, 14.f), rgba(255, 255, 255), "Abc");
            }
            accessibility::item(accessibility::e_role::image, "Thing");
        }
        else
            widgets::text("Only a text");
        if (look == 5)
            widgets::drags(t_song{ 1 }, "The song's name##5");
        else if (look == 6)
            widgets::drags(t_song{ 1 }, [] { widgets::button("3 songs"); });
        else
            widgets::drags(t_song{ 1 });
    }
    stays.reset();
    window::end();
}

struct t_pixels {
    std::vector<unsigned char> all;
    int width;
    const unsigned char* at(int x, int y) const { return &all[((size_t)y * width + x) * 4]; }
};
static t_pixels pixels(t_page& app) {
    app.frames(1);
    return { app.picture(), 800 };
}
static int different(const t_pixels& a, t_vec2 from_a, const t_pixels& b, t_vec2 from_b, t_vec2 size, int tolerance = 2) { // how many
    int count = 0;
    for (int y = 0; y < (int)size.y; y++)
        for (int x = 0; x < (int)size.x; x++) {
            const unsigned char *one = a.at((int)from_a.x + x, (int)from_a.y + y), *other = b.at((int)from_b.x + x, (int)from_b.y + y);
            count += abs(one[0] - other[0]) > tolerance || abs(one[1] - other[1]) > tolerance || abs(one[2] - other[2]) > tolerance;
        }
    return count;
}

static void what_it_looks_like() {
    static const char* const names[] = { "Thing", "A card with a text", "Thing", "Only a text", "Thing", "", "", "A form", "Thing" };
    now = {};
    for (look = 0; look < 9; look++) {
        if (look == 5 || look == 6) // those come further down
            continue;
        there = true;
        t_page app(pictures);
        app.use([] { style::window::noise = 0.f; });
        app.mouse(at(700.f, 500.f));
        app.settle();
        const t_pixels before = pixels(app);
        t_rect rect;
        app.use([&] {
            for (const accessibility::t_node& node : std::span(accessibility::tree().nodes.data(), accessibility::tree().count))
                if (node.name == names[look] && rect.width() <= 0.f) // a text area after it is called that as well
                    rect = node.rect;
        });
        if (look == 1)
            rect.expand(t_vec2(4.f, 4.f));
        const t_vec2 held = rect.center();
        if (look == 7) // the text is at the top of the card
            rect = from_the_right ? t_rect(rect.max.x - 176.f, rect.min.y, rect.max.x, rect.min.y + 130.f) : t_rect(rect.min, rect.min + t_vec2(176.f, 130.f));
        const t_vec2 by(from_the_right ? -130.f : 130.f, 210.f);
        app.mouse(held);
        app.button(true);
        app.mouse(held + by * 0.5f);
        app.mouse(held + by);
        app.settle();
        const t_pixels after = pixels(app);
        const int there_now = different(before, rect.min, after, rect.min + by, rect.size(), 3), at_first = different(before, rect.min, after, rect.min, rect.size(), 3);
        const std::string name = look == 0 ? "a button" : look == 1 ? "a card" : look == 2 ? "one with an effect" : look == 3 ? "a text" : look == 4 ? "one with a shader" : look == 7 ? "one with scroll areas in it" : "one that's always from the left";
        const int all = (int)(rect.width() * rect.height());
        if (look == 3) // on glass, so that it can be read
            check(there_now > all / 2, "a text goes along on glass");
        else if (look == 1) // its color is see-through, there's glass under it as well
            check(there_now > all / 2, "a card goes along on glass");
        else
            check(there_now <= all / 100, (name + " goes along the way it looks, " + std::to_string(there_now) + " of " + std::to_string(all) + " pixels are different").c_str());
        check(at_first > all / 20, (name + " is faint where it comes from").c_str());

        // it's still there when what it was isn't
        there = false;
        app.settle();
        const t_pixels gone = pixels(app);
        check(different(after, rect.min + by, gone, rect.min + by, rect.size(), 3) <= all / 100, (name + " goes on when where it comes from is gone").c_str());
        app.button(false);
        there = true;
        app.mouse(at(700.f, 500.f));
        app.settle();
        const t_pixels again = pixels(app);
        check(different(before, t_vec2(0.f, 0.f), again, t_vec2(0.f, 0.f), t_vec2(800.f, 600.f), 3) == 0, (name + " leaves nothing behind").c_str());
    }
    for (look = 5; look <= 6; look++) {
        t_page app(pictures);
        app.pick_up("Only a text", t_vec2(80.f, 200.f));
        app.frames(3);
        app.use([] {
            const core::t_surface* const s = core::find(hash("##dragged"));
            check(s && s->frame == core::frame(), look == 5 ? "a label goes along" : "widgets of the app do");
        });
        app.button(false);
        app.settle();
    }
    look = 0;
}

// a card full of things that go along with the mouse themselves

static struct t_moving {
    bool on_its_way = false;
    t_rect area;
    double scrolled = 0.0;
    float knob = 0.5f, own = 0.f;
    std::vector<std::string> rows = { "Ann", "Ben", "Cleo" };
    std::string copied;
} moving;

static void moving_things() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    widgets::card([] {
        moving.area.min = core::in_window(core::cursor());
        scroll_area::begin("area", t_vec2(200.f, 80.f));
        for (int i = 0; i < 30; i++)
            widgets::text(("Line " + std::to_string(i)).c_str());
        moving.scrolled = core::surface()->scroll;
        scroll_area::end();
        moving.area.max = core::in_window(core::cursor());
        widgets::markdown("words", "Some words that can be selected");
        widgets::table("Names", moving.rows, {
            { "Name", [](const std::string& row) { return row; }, { .width = layout::fixed(150.f) } },
            { "Length", [](const std::string& row) { return std::to_string(row.size()); }, { .width = layout::fixed(100.f) } },
        }, { .height = 100.f });
        widgets::t_custom knob = widgets::custom("Knob", { .size = { 40.f, 40.f }, .role = accessibility::e_role::slider, .about = { .amount = moving.knob, .min = 0.f, .max = 1.f } });
        knob.slide(&moving.knob, widgets::slide_turn);
        const widgets::t_custom own = widgets::custom("Canvas", { .size = { 60.f, 40.f }, .flags = core::item_moves });
        if (own.held)
            moving.own = own.mouse().x;
        widgets::button("A button");
    });
    moving.on_its_way = widgets::drags(t_song{ 1 });
    window::end();
}

static void what_moves_by_itself() {
    moving = {};
    t_page app(moving_things);
    const auto stays = [&](t_vec2 from, t_vec2 by, const char* what) {
        app.mouse(from);
        app.button(true);
        app.mouse(from + by * 0.5f);
        app.mouse(from + by);
        check(!moving.on_its_way, what);
        app.button(false);
        app.settle();
    };
    const float side = from_the_right ? -1.f : 1.f, end = moving.area.min.x + side * 200.f;
    stays(t_vec2(end - side * 2.f, moving.area.min.y + 6.f), t_vec2(0.f, 30.f), "a scrollbar in a card moves, the card doesn't");
    check(moving.scrolled > 50.0, "that's what it was held for");
    const double before = moving.scrolled;
    stays(t_vec2(end - side * 8.f, moving.area.min.y + 38.f), t_vec2(0.f, 20.f), "nor does it from a little to the side of that");
    check(moving.scrolled > before + 50.0, "that's still the scrollbar");
    const t_rect words = app.rect("Some words that can be selected");
    stays(t_vec2(words.min.x + 4.f, words.center().y), t_vec2(60.f, 0.f), "a text is selected");
    app.press("Ctrl+C");
    app.use([] { moving.copied = platform::clipboard(); });
    check(moving.copied.size() > 3, "it is");
    const t_rect name = app.rect("Name");
    stays(name.center(), t_vec2(side * 30.f, 0.f), "a column of a table is taken elsewhere");
    stays(t_vec2(from_the_right ? app.rect("Name").min.x : app.rect("Name").max.x, name.center().y), t_vec2(side * 40.f, 0.f), "or gets wider");
    check(fabsf(app.rect("Name").width() - name.width()) > 20.f, "it does");
    stays(app.rect("Knob").min + t_vec2(20.f, 20.f), t_vec2(0.f, -20.f), "a knob of the app turns");
    check(moving.knob > 0.55f, "with slide()");
    stays(app.rect("Canvas").min + t_vec2(10.f, 10.f), t_vec2(20.f, 0.f), "and something else of the app keeps the mouse when it says so");
    check(moving.own > 0.3f, "which it can use");
    app.pick_up("A button");
    check(moving.on_its_way, "by a button it goes along");
    app.button(false);
    app.settle();
}

static bool named = false; // a label goes along, not the card
static void small_places() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    core::drawlist()->fill_rect(t_vec2(0.f, 0.f), ui::size, rgba(30, 30, 30));
    layout::row({ layout::fixed(300.f) }, [] { widgets::card([] { widgets::text("A wide card"); }); });
    widgets::drags(t_song{ 1 }, named ? "One" : nullptr);
    core::set_cursor(t_vec2(10.f, 200.f));
    widgets::button("Small");
    widgets::takes<t_song>();
    core::set_cursor(t_vec2(10.f, 300.f));
    widgets::text("A text");
    widgets::drags(t_song{ 2 });
    core::set_cursor(t_vec2(10.f, 400.f));
    layout::row({ layout::fixed(250.f) }, [] { widgets::card([] { widgets::text("Next to this one"); }); });
    widgets::takes<t_song>(widgets::takes_between);
    window::end();
}

static void what_it_would_hide() { // is in front of it
    t_pixels shown[2];
    t_rect small;
    for (int i = 0; i < 2; i++) {
        named = i == 1;
        t_page app(small_places);
        app.use([] { style::window::noise = 0.f; });
        small = app.rect("Small");
        app.mouse(app.rect("A wide card").center());
        app.button(true);
        app.mouse(at(100.f, 150.f));
        app.mouse(small.center());
        app.settle();
        shown[i] = pixels(app);
    }
    named = false;
    const t_vec2 size = whole(small.size() * 0.5f) - t_vec2(4.f, 4.f), corner = small.min + t_vec2(from_the_right ? size.x + 4.f : 4.f, 4.f); // the label is on the other side of the mouse
    check(different(shown[0], corner, shown[1], corner, size) == 0, "a small place shows, and isn't hidden by what's held over it");

    const auto line = [&](const char* what) { // whether it's in front of that
        t_page app(small_places);
        app.use([] { style::window::noise = 0.f; });
        const t_rect onto = app.rect("Next to this one");
        app.mouse(app.rect(what).center());
        app.button(true);
        app.mouse(at(100.f, 150.f));
        app.mouse(onto.center() + t_vec2(0.f, 16.f));
        app.settle();
        const t_pixels all = pixels(app);
        t_vec4 color;
        app.use([&] { color = style::t_tone(style::tones::accent).get(); });
        for (int y = (int)onto.max.y; y < (int)onto.max.y + 20; y++) {
            const unsigned char* const one = all.at((int)onto.center().x, y);
            if (fabsf(one[0] / 255.f - color.x) < 0.02f && fabsf(one[1] / 255.f - color.y) < 0.02f && fabsf(one[2] / 255.f - color.z) < 0.02f)
                return true;
        }
        return false;
    };
    check(line("A wide card"), "the line goes over something as wide as it");
    check(!line("A text"), "and under a short text");
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && std::string_view(argv[1]) == "--from-the-right";
    if (!testing::start())
        return 1;
    from_one_to_another();
    ended();
    by_what_is_in_it();
    quickly();
    where_it_goes();
    what_it_looks_like();
    what_moves_by_itself();
    what_it_would_hide();
    return testing::finish();
}
