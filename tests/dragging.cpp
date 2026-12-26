#include <ui/testing/testing.h>
#include <algorithm>
#include <memory>
#include <random>
#include <shaders/across.h>

// dragging things from one widget to another: drags() and takes(), what's next to the mouse meanwhile, and lists whose rows the user
// puts in another order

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

// lists

struct t_row {
    int id = 0;
    float height = 0.f;
    bool operator==(const t_row&) const = default;
};
struct t_plain_row { int id; }; // can't be compared
static struct t_lists {
    std::vector<t_row> rows, others;
    std::vector<t_plain_row> plain;
    std::vector<std::unique_ptr<int>> owned;
    int changed = 0, others_changed = 0;
    bool shares = false;
    float min_width = 0.f;
    int remove = -1; // this one takes itself out
    std::vector<int> favorites;
} lists_now;

static void draw_row(int id, float height) {
    widgets::text(("Row " + std::to_string(id)).c_str());
    if (height > 0.f)
        core::layout(t_vec2(10.f, height));
}

static void two_lists() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    core::set_cursor(t_vec2(10.f, 10.f));
    scroll_area::begin("left", t_vec2(300.f, 400.f));
    if (widgets::list("Rows", &lists_now.rows, [](t_row& row) {
        draw_row(row.id, row.height);
        if (lists_now.remove == row.id) {
            lists_now.remove = -1;
            lists_now.rows.erase(lists_now.rows.begin() + (&row - lists_now.rows.data()));
        }
    }, { .min_width = lists_now.min_width, .shares = lists_now.shares }))
        lists_now.changed++;
    scroll_area::end();
    core::set_cursor(t_vec2(400.f, 10.f));
    scroll_area::begin("right", t_vec2(300.f, 400.f));
    if (widgets::list("Others", &lists_now.others, [](t_row& row) { draw_row(row.id, row.height); }, { .shares = lists_now.shares }))
        lists_now.others_changed++;
    widgets::list("Plain", &lists_now.plain, [](t_plain_row& row, int) { draw_row(row.id, 0.f); });
    widgets::list("Owned", &lists_now.owned, [](std::unique_ptr<int>& row) { draw_row(*row, 0.f); });
    scroll_area::end();
    core::set_cursor(t_vec2(10.f, 450.f));
    widgets::button("Favorites");
    if (const auto row = widgets::takes<t_row>())
        lists_now.favorites.push_back(row->id);
    widgets::button("New row");
    widgets::drags(t_row{ 99, 0.f });
    window::end();
}

static std::vector<int> ids(const auto& rows) {
    std::vector<int> out;
    for (const auto& row : rows)
        out.push_back(row.id);
    return out;
}
static std::vector<int> ids(const std::vector<std::unique_ptr<int>>& rows) {
    std::vector<int> out;
    for (const auto& row : rows)
        out.push_back(*row);
    return out;
}
static void rows_from(std::vector<t_row>& rows, int first, int count, float height = 0.f) {
    rows.clear();
    for (int i = 0; i < count; i++)
        rows.push_back({ first + i, height });
}

static void another_order() {
    lists_now = {};
    rows_from(lists_now.rows, 1, 5);
    t_page app(two_lists);
    app.drag("Row 1", "Row 4", { 0.1f, 0.9f });
    is(ids(lists_now.rows), "2 3 4 1 5", "a row is put under another one");
    app.drag("Row 1", "Row 2", { 0.1f, 0.1f });
    is(ids(lists_now.rows), "1 2 3 4 5", "and over one");
    check(lists_now.changed == 2, "it says so when they changed, once each");
    app.drag("Row 3", "Row 5", { 0.1f, 6.f });
    is(ids(lists_now.rows), "1 2 4 5 3", "anywhere under the last one is the end");
    app.drag("Row 4", "Row 2", { 0.1f, 0.9f });
    app.drag("Row 4", "Row 5", { 0.1f, 0.1f });
    is(ids(lists_now.rows), "1 2 4 5 3", "next to where it was it stays there");
    check(lists_now.changed == 3, "that's no change");
    app.drag("Row 4", "Favorites");
    is(ids(lists_now.rows), "1 2 4 5 3", "what takes one from the list gets a copy");
    is(lists_now.favorites, "4", "which arrives there");
    app.pick_up("Row 1");
    app.press(keys::escape);
    app.put_down(app.rect("Row 3").center());
    is(ids(lists_now.rows), "1 2 4 5 3", "escape leaves all of them where they were");
}

static void by_keys() {
    lists_now = {};
    rows_from(lists_now.rows, 1, 40);
    t_page app(two_lists);
    app.click("Row 2");
    app.press(keys::down, { keys::alt });
    is({ lists_now.rows[0].id, lists_now.rows[1].id, lists_now.rows[2].id }, "1 3 2", "alt and down moves the row the keyboard is in");
    app.use([] { check(accessibility::announced == "3 of 40", "a reader hears where it is now"); });
    for (int i = 0; i < 30; i++)
        app.press(keys::down, { keys::alt });
    check(lists_now.rows[32].id == 2, "it stays the one that's moved");
    const accessibility::t_node* const node = app.find("Row 2");
    check(node && !(node->state & accessibility::state_hidden), "and is scrolled along with");
    app.press(keys::up, { keys::alt });
    check(lists_now.rows[31].id == 2, "alt and up moves it back");
    for (int i = 0; i < 40; i++)
        app.press(keys::up, { keys::alt });
    check(lists_now.rows[0].id == 2, "up to the first place and no further");
}

static void from_list_to_list() {
    lists_now = {};
    rows_from(lists_now.rows, 1, 3);
    rows_from(lists_now.others, 11, 3);
    t_page app(two_lists);
    app.drag("Row 1", "Row 12", { 0.1f, 0.9f });
    check(lists_now.rows.size() == 3 && lists_now.others.size() == 3, "rows stay in their list");
    lists_now.shares = true;
    app.settle();
    app.drag("Row 1", "Row 12", { 0.1f, 0.9f });
    is(ids(lists_now.rows), "2 3", "unless they're shared, then it leaves the one");
    is(ids(lists_now.others), "11 12 1 13", "and is in the other");
    check(lists_now.changed == 1 && lists_now.others_changed == 1, "both say so");
    app.drag("Row 11", "Row 2", { 0.1f, 0.1f }); // this one is drawn before the one it comes from
    is(ids(lists_now.rows), "11 2 3", "and the other way around");
    is(ids(lists_now.others), "12 1 13", "it leaves that one too");
    app.drag("New row", "Row 3", { 0.1f, 0.1f });
    is(ids(lists_now.rows), "11 2 99 3", "they take what comes from elsewhere");
    for (const char* const row : { "Row 11", "Row 2", "Row 99", "Row 3" })
        app.drag(row, "Row 13", { 0.1f, 0.9f });
    is(ids(lists_now.rows), "", "one can be emptied");
    is(ids(lists_now.others), "12 1 13 3 99 2 11", "into the other");
    app.pick_up("Row 1");
    app.put_down(at(100.f, 200.f));
    is(ids(lists_now.rows), "1", "and an empty one takes them");
}

static void changed_meanwhile() {
    lists_now = {};
    rows_from(lists_now.rows, 1, 5);
    for (int i = 21; i <= 24; i++)
        lists_now.plain.push_back({ i });
    for (int i = 31; i <= 33; i++)
        lists_now.owned.push_back(std::make_unique<int>(i));
    t_page app(two_lists);
    app.pick_up("Row 2");
    lists_now.rows.insert(lists_now.rows.begin(), { { 50 }, { 51 } });
    app.frames(3);
    app.put_down(app.rect("Row 5").center() + t_vec2(0.f, 4.f));
    is(ids(lists_now.rows), "50 51 1 3 4 5 2", "it's still that row when the app adds some meanwhile");
    app.pick_up("Row 3");
    std::erase_if(lists_now.rows, [](const t_row& row) { return row.id == 3; });
    app.frames(3);
    app.put_down(app.rect("Row 50").center());
    is(ids(lists_now.rows), "50 51 1 4 5 2", "and when it's gone none of the others moves");

    app.drag("Row 21", "Row 23", { 0.1f, 0.9f });
    is(ids(lists_now.plain), "22 23 21 24", "rows that can't be compared move as well");
    app.pick_up("Row 22");
    lists_now.plain.insert(lists_now.plain.begin(), { 60 });
    app.frames(3);
    app.put_down(app.rect("Row 24").center() + t_vec2(0.f, 4.f));
    is(ids(lists_now.plain), "60 22 23 21 24", "but not when there are more by then, it could be any");
    app.drag("Row 33", "Row 31", { 0.1f, 0.1f });
    is(ids(lists_now.owned), "33 31 32", "and ones that can't be copied");
    app.drag("Row 33", "Favorites");
    check(lists_now.favorites.empty(), "nothing else takes those");

    lists_now.remove = 1;
    app.settle();
    is(ids(lists_now.rows), "50 51 4 5 2", "a row can take itself out");
    app.drag("Row 2", "Row 50", { 0.1f, 0.1f });
    is(ids(lists_now.rows), "2 50 51 4 5", "they can be moved after that");
}

static void next_to_each_other() {
    lists_now = {};
    lists_now.min_width = 80.f;
    rows_from(lists_now.rows, 1, 7);
    t_page app(two_lists);
    const float before = from_the_right ? 0.9f : 0.1f, after = from_the_right ? -1.5f : 2.5f; // the cell is wider than what's in it
    app.drag("Row 1", "Row 5", { after, 0.5f });
    is(ids(lists_now.rows), "2 3 4 5 1 6 7", "in a grid it goes next to another one");
    app.drag("Row 7", "Row 2", { before, 0.5f });
    is(ids(lists_now.rows), "7 2 3 4 5 1 6", "on either side");
    app.click("Row 3");
    app.press(from_the_right ? keys::left : keys::right, { keys::alt });
    is(ids(lists_now.rows), "7 2 4 3 5 1 6", "the arrows move it to the side");
}

static void at_the_edge() {
    lists_now = {};
    rows_from(lists_now.rows, 1, 2000);
    t_page app(two_lists);
    app.pick_up("Row 2");
    app.mouse(at(100.f, 405.f)); // the area ends at 410
    app.frames(300);
    int last = 0;
    app.use([&] {
        for (const accessibility::t_node& node : std::span(accessibility::tree().nodes.data(), accessibility::tree().count))
            if (node.name.starts_with("Row ") && !(node.state & accessibility::state_hidden))
                last = larger(last, atoi(node.name.c_str() + 4));
    });
    check(last > 100, ("held at the edge it scrolls there, row " + std::to_string(last) + " shows after 5 seconds").c_str());
    app.button(false);
    app.settle();
    const auto at = std::find(lists_now.rows.begin(), lists_now.rows.end(), t_row{ 2 }) - lists_now.rows.begin();
    check(at > 100 && lists_now.rows.size() == 2000 && lists_now.rows[0].id == 1 && lists_now.rows[1].id == 3, ("and it's put where it was let go, at " + std::to_string(at)).c_str());
}

static void any_number_of_times() { // against a list that only does the same
    lists_now = {};
    std::mt19937 dice(from_the_right ? 5 : 4);
    const auto roll = [&](int sides) { return (int)(dice() % sides); };
    for (int i = 1; i <= 12; i++)
        lists_now.rows.push_back({ i, (float)(roll(3) * 5) }); // all of them show, so nothing scrolls
    std::vector<int> wanted = ids(lists_now.rows);
    t_page app(two_lists);
    bool right = true, apart = true;
    for (int n = 0; n < 60 && right; n++) {
        const int from = roll(12), to = roll(12), id = wanted[from], onto = wanted[to];
        const bool after = roll(2) != 0;
        app.drag("Row " + std::to_string(id), "Row " + std::to_string(onto), { 0.1f, after ? 0.9f : 0.1f });
        // the text is only the row's first line, under its middle is still over the row's when there's more of it
        const float more = std::find_if(lists_now.rows.begin(), lists_now.rows.end(), [&](const t_row& row) { return row.id == onto; })->height;
        const float line = app.rect("Row " + std::to_string(onto)).height();
        const bool under = after && line * 0.9f > (line + (more > 0.f ? more + style::general::spacing.y : 0.f)) * 0.5f;
        if (from != to) {
            wanted.erase(wanted.begin() + from);
            const int at = (int)(std::find(wanted.begin(), wanted.end(), onto) - wanted.begin());
            wanted.insert(wanted.begin() + at + (under ? 1 : 0), id);
        }
        right = ids(lists_now.rows) == wanted;
        if (!right)
            check(false, ("row " + std::to_string(id) + (under ? " under " : " over ") + std::to_string(onto) + ": " + text(ids(lists_now.rows)) + " and not " + text(wanted)).c_str());
        float y = -1.f;
        for (const int one : wanted) {
            const accessibility::t_node* const node = app.find("Row " + std::to_string(one));
            apart &= node && node->rect.min.y > y;
            y = node ? node->rect.max.y : y;
        }
    }
    check(right, "60 times in a row each one is where it should be");
    check(apart, "and shows there");
}

static void keeps_what_it_has() { // what's open in a row and what's typed go along with it
    static std::vector<t_row> rows;
    static std::string typed;
    rows_from(rows, 1, 4);
    typed.clear();
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        widgets::list("Folds", &rows, [](t_row& row) {
            widgets::fold(("Fold " + std::to_string(row.id)).c_str(), [&] { widgets::text(("Inside " + std::to_string(row.id)).c_str()); });
            if (row.id == 3)
                widgets::text_box("Write", &typed);
        });
        window::end();
    });
    app.click("Fold 2");
    check(app.has("Inside 2"), "a fold in a row opens");
    app.click("Write");
    app.type("ab");
    app.press(keys::down, { keys::alt });
    is(ids(rows), "1 2 4 3", "the keys work in a text box in it");
    app.type("c");
    check(typed == "abc", "which goes on being typed into");
    for (int i = 0; i < 2; i++)
        app.press(keys::up, { keys::alt });
    is(ids(rows), "1 3 2 4", "it goes past the one that's open");
    check(app.has("Inside 2") && !app.has("Inside 3") && !app.has("Inside 4") && !app.has("Inside 1"), "that one stays open, and none of the others opens");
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
    another_order();
    by_keys();
    from_list_to_list();
    changed_meanwhile();
    next_to_each_other();
    at_the_edge();
    any_number_of_times();
    keeps_what_it_has();
    return testing::finish();
}
