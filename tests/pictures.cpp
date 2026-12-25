#include <ui/resources/loading.h>
#include <ui/resources/read_picture.h>
#include <ui/system/paths.h>
#include <ui/testing/testing.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <random>
#include <thread>

// pictures out of files: what's read of them, and how they show. the files are in pictures/, all of the same picture

using namespace celosia;
using testing::check;
namespace pictures = resources::pictures;

static bool from_the_right = false;

struct t_page : testing::t_app {
    t_page(void (*page)()) : t_app(page) {
        use([] { ui::right_to_left = from_the_right; });
        settle();
    }
};

template<class T> static void in_window(const T& items) {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    scroll_area::begin("all", core::available());
    items();
    scroll_area::end();
    window::end();
}

struct t_folder { // that's gone after the test
    std::string path;
    t_folder() {
        const std::filesystem::path at = std::filesystem::temp_directory_path() / ("celosui_pictures_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(at);
        path = utf8_of(at);
    }
    ~t_folder() { std::filesystem::remove_all(path_of(path)); }
    std::string at(const std::string& name) const { return utf8_of(path_of(path) / path_of(name)); }
    std::string make(const std::string& name, int width, int height, uint32_t (*color)(int x, int y)) const { // a png in there
        std::vector<unsigned char> rgba;
        for (int i = 0; i < width * height; i++)
            for (int c = 0; c < 4; c++)
                rgba.push_back((unsigned char)(color(i % width, i / width) >> c * 8));
        resources::images::save(at(name), rgba, width, height);
        return at(name);
    }
};

static const std::string folder = PICTURES;
static std::string file(const char* name) { return folder + "/" + name; }

using t_bytes = std::vector<unsigned char>;
static void write(const std::string& path, const t_bytes& bytes) { std::ofstream(path_of(path), std::ios::binary).write((const char*)bytes.data(), (std::streamsize)bytes.size()); }

static t_bytes read(const t_bytes& bytes, int width, int height) { return reading::pixels(bytes.data(), bytes.size(), reading::head(bytes.data(), bytes.size()), width, height).rgba; }

static float apart(const t_bytes& a, const t_bytes& b, bool colors = true) { // on average, of 255
    if (a.empty() || a.size() != b.size())
        return 255.f;
    double sum = 0.0;
    for (size_t i = 0; i < a.size(); i += 4)
        if (colors)
            for (int c = 0; c < 4; c++)
                sum += abs(a[i + c] - b[i + c]);
        else
            sum += 4 * abs(a[i] - (int)(b[i] * 0.299f + b[i + 1] * 0.587f + b[i + 2] * 0.114f + 0.5f)); // how bright it is
    return (float)(sum / (double)a.size());
}

// reading them

static t_bytes bmp(const t_bytes& rgba, int width, int height) {
    t_bytes out(54);
    const auto number = [&](size_t at, uint32_t value) { memcpy(&out[at], &value, 4); };
    out[0] = 'B', out[1] = 'M';
    number(10, 54), number(14, 40), number(18, (uint32_t)width), number(22, (uint32_t)height), number(26, 1 | 24 << 16);
    for (int y = height - 1; y >= 0; y--) {
        for (int x = 0; x < width; x++)
            for (int c = 2; c >= 0; c--)
                out.push_back(rgba[((size_t)y * width + x) * 4 + c]);
        out.resize((out.size() - 54 + 3) / 4 * 4 + 54);
    }
    number(2, (uint32_t)out.size());
    return out;
}

static void kinds() {
    const t_bytes plain = reading::bytes(file("plain.png"));
    const std::pair<int, int> sizes[] = { { 96, 72 }, { 70, 50 }, { 48, 36 }, { 31, 24 }, { 16, 12 }, { 9, 7 }, { 5, 4 }, { 96, 1 }, { 1, 1 } };
    const auto same = [&](const t_bytes& bytes, float most, bool colors = true) {
        const reading::t_head head = reading::head(bytes.data(), bytes.size());
        bool all = head.width == 96 && head.height == 72 && head.turned == 1;
        for (const auto& [width, height] : sizes)
            all &= apart(read(bytes, width, height), read(plain, width, height), colors) < (width < 8 ? most + 2.f : most); // those are averages of a few averages
        return all;
    };
    int width = 0, height = 0;
    check(apart(read(plain, 96, 72), resources::images::decode(plain.data(), (int)plain.size(), &width, &height)) == 0.f && width == 96 && height == 72, "a png is read as it is");
    check(same(reading::bytes(file("444.jpg")), 2.f), "a jpeg looks the same, in all sizes");
    check(same(reading::bytes(file("422.jpg")), 3.f) && same(reading::bytes(file("420.jpg")), 3.f), "one that has its colors in fewer pixels");
    check(same(reading::bytes(file("progressive.jpg")), 3.f) && same(reading::bytes(file("restarts.jpg")), 3.f), "one that gets sharper bit by bit, and one that starts again and again");
    check(same(reading::bytes(file("grey.jpg")), 2.f, false) && same(reading::bytes(file("cmyk.jpg")), 2.f), "without colors, and with those of a printer");
    check(same(reading::bytes(file("palette.png")), 4.f) && same(reading::bytes(file("picture.gif")), 4.f) && same(bmp(read(plain, 96, 72), 96, 72), 0.1f), "other kinds of files");
}

static void sideways() {
    const t_bytes file = reading::bytes(::file("turned.jpg"));
    size_t at = 0; // of the number that says how it's turned
    for (size_t i = 0; i + 12 < file.size() && !at; i++)
        if (!memcmp(&file[i], "\x01\x12\x00\x03\x00\x00\x00\x01", 8))
            at = i + 9;
    // red green
    // blue yellow
    const char* const corners[] = { "rgby", "gryb", "ybgr", "byrg", "rbgy", "bryg", "ygbr", "gyrb" };
    const auto looks = [](const t_bytes& rgba, int width, int height) {
        std::string out;
        for (const auto& [x, y] : { std::pair(0.25f, 0.25f), { 0.75f, 0.25f }, { 0.25f, 0.75f }, { 0.75f, 0.75f } }) {
            const unsigned char* const c = &rgba[((size_t)(y * height) * width + (size_t)(x * width)) * 4];
            out += c[0] > 1.5f * c[1] ? 'r' : c[2] > 1.5f * c[1] ? 'b' : c[1] > 1.5f * c[0] ? 'g' : 'y';
        }
        return out;
    };
    bool all = at > 0, small = true;
    for (int turned = 1; turned <= 8 && at; turned++) {
        t_bytes one = file;
        one[at] = (unsigned char)turned;
        const reading::t_head head = reading::head(one.data(), one.size());
        const int width = turned < 5 ? 96 : 72, height = turned < 5 ? 72 : 96;
        const char* const wanted = corners[turned - 1];
        all &= head.width == width && head.height == height && looks(read(one, width, height), width, height) == wanted;
        small &= looks(read(one, width / 4, height / 4), width / 4, height / 4) == wanted;
    }
    check(all && small, "a photo is the right way up, however the camera was held");

    t_bytes other = file; // the same numbers the other way around
    for (size_t i = 0; i + 14 < other.size(); i++)
        if (!memcmp(&other[i], "Exif", 4)) {
            const unsigned char exif[] = "II*\0\x08\0\0\0\x01\0\x12\x01\x03\0\x01\0\0\0\x06\0\0";
            memcpy(&other[i + 6], exif, sizeof(exif));
            break;
        }
    const reading::t_head head = reading::head(other.data(), other.size());
    check(head.turned == 6 && head.width == 72, "one from another kind of camera too");
}

static void see_through() {
    t_bytes rgba;
    for (int i = 0; i < 8 * 8; i++) { // red next to what can't be seen, but is green
        const bool red = i % 8 < 5;
        rgba.insert(rgba.end(), { (unsigned char)(red ? 255 : 0), (unsigned char)(red ? 0 : 255), 0, (unsigned char)(red ? 255 : 0) });
    }
    const t_bytes png = resources::images::png(rgba, 8, 8), four = read(png, 4, 4), two = read(png, 2, 2);
    const auto is = [](const unsigned char* c, int r, int g, int b, int a) { return c[0] == r && c[1] == g && c[2] == b && abs(c[3] - a) <= 1; };
    check(!reading::pixels(png.data(), png.size(), reading::head(png.data(), png.size()), 4, 4).opaque && is(&four[4], 255, 0, 0, 255) && is(&four[8], 255, 0, 0, 128) && four[15] == 0 && is(&two[4], 255, 0, 0, 64), "what can't be seen doesn't get mixed in");
    check(is(&four[12], 255, 0, 0, 0) && is(&read(png, 8, 8)[5 * 4], 255, 0, 0, 0), "and has the color of what's next to it, for when it's drawn larger or smaller");
}

static void broken() {
    std::minstd_rand random(7);
    int read_some = 0;
    bool sizes = true;
    const auto same_size = [&](const t_bytes& bytes) {
        const reading::t_head head = reading::head(bytes.data(), bytes.size());
        if (!head.width)
            return;
        for (const int part : { 1, 3, 9 }) {
            const int width = larger(head.width / part, 1), height = larger(head.height / part, 1);
            if ((size_t)width * height > 1 << 22) // it only says that it's that large
                continue;
            const t_bytes out = reading::pixels(bytes.data(), bytes.size(), head, width, height).rgba;
            sizes &= out.empty() || out.size() == (size_t)width * height * 4;
            read_some += !out.empty();
        }
    };
    for (const char* const name : { "444.jpg", "420.jpg", "progressive.jpg", "restarts.jpg", "grey.jpg", "cmyk.jpg", "turned.jpg", "plain.png", "palette.png", "picture.gif" }) {
        const t_bytes whole = reading::bytes(file(name));
        for (size_t size = 0; size < whole.size(); size += 1 + whole.size() / 40)
            same_size(t_bytes(whole.begin(), whole.begin() + size));
        for (int i = 0; i < 60; i++) {
            t_bytes other = whole;
            for (int n = 1 + (int)(random() % 6); n > 0; n--)
                other[random() % (n % 2 ? other.size() : smaller<size_t>(other.size(), 700))] = (unsigned char)random();
            same_size(other);
        }
    }
    check(sizes && read_some > 500, "broken files don't break anything, and what's left of a photo is shown");

    t_bytes png = reading::bytes(file("plain.png")), jpeg = reading::bytes(file("444.jpg"));
    png[16] = png[20] = 0x7f;
    for (size_t i = 0; i + 9 < jpeg.size(); i++)
        if (jpeg[i] == 0xff && jpeg[i + 1] == 0xc0)
            jpeg[i + 5] = jpeg[i + 6] = jpeg[i + 7] = jpeg[i + 8] = 0xff;
    check(!reading::head(png.data(), png.size()).width && !reading::head(jpeg.data(), jpeg.size()).width, "a small file that claims to be huge isn't read");
    check(!reading::head(folder).width && !reading::head(file("nothing.png")).width && !reading::head("").width && reading::bytes(folder).empty(), "neither is what isn't a file");
}

// showing them

static std::string wide, tall, small_one, logo, missing;
static float across = 200.f;
static int clicks = 0;

static uint32_t halves(int x, int) { return x < 400 ? 0xff2030e0 : 0xffe06030; } // red, and blue on the right
static uint32_t quarters(int x, int y) { return x < 100 || y < 400 ? 0xff40c040 : 0xffffffff; }
static uint32_t ring(int x, int y) { return (x - 32) * (x - 32) + (y - 32) * (y - 32) < 28 * 28 ? 0xff30c0ff : 0; }

struct t_shot { // what the window looks like
    t_bytes rgba;
    int width = 800;
    explicit t_shot(testing::t_app& app) : rgba(app.picture()) {}
    const unsigned char* at(t_vec2 pos) const { return &rgba[((size_t)pos.y * width + (size_t)pos.x) * 4]; }
    bool is(t_vec2 pos, uint32_t color, int off = 6) const {
        for (int c = 0; c < 3; c++)
            if (abs(at(pos)[c] - (int)(color >> c * 8 & 255)) > off)
                return false;
        return true;
    }
};

static bool is_size(testing::t_app& app, const char* name, float width, float height) {
    const accessibility::t_node* const it = app.find(name);
    return it && abs(it->rect.width() - width) < 0.6f && abs(it->rect.height() - height) < 0.6f;
}

static void shapes() {
    t_folder folder;
    wide = folder.make("wide.png", 800, 400, halves), tall = folder.make("tall.png", 200, 800, quarters), small_one = folder.make("small.png", 64, 64, ring);
    missing = folder.at("missing.jpg");
    clicks = 0;
    t_page app([] {
        in_window([] {
            widgets::picture(wide, { 200.f, 200.f });
            widgets::picture(tall, { 200.f, 200.f }, { .name = "A tower" });
            widgets::picture(small_one, { 200.f, 200.f });
            widgets::picture(missing, { 200.f, 50.f });
            core::push_id("again");
            clicks += widgets::picture(wide, { 100.f, 100.f }, { .how = widgets::picture_fills, .button = true, .name = "Filled" });
            widgets::picture(tall, { 300.f, 100.f }, { .how = widgets::picture_inside, .name = "Inside" });
            core::pop_id();
        });
    });
    check(is_size(app, "wide.png", 200.f, 100.f) && is_size(app, "A tower", 50.f, 200.f) && is_size(app, "small.png", 64.f, 64.f), "a picture is as large as it fits, but no larger than it is");
    check(is_size(app, "Filled", 100.f, 100.f) && is_size(app, "Inside", 300.f, 100.f) && is_size(app, "missing.jpg", 200.f, 50.f), "or takes all of its room");
    app.show("Filled");
    app.hover("missing.jpg");
    {
        const t_shot shot(app);
        const t_rect filled = app.find("Filled")->shown;
        check(shot.is(filled.center() - t_vec2(3.f, 0.f), 0x2030e0) && shot.is(filled.center() + t_vec2(3.f, 0.f), 0xe06030) && shot.is(filled.min + t_vec2(10.f, 50.f), 0x2030e0) && shot.is(filled.max - t_vec2(10.f, 50.f), 0xe06030), "its middle shows when it's cut");
        const t_rect in = app.find("Inside")->shown;
        check(shot.is(t_vec2(in.center().x, in.min.y + 20.f), 0x40c040) && !shot.is(t_vec2(in.center().x - 20.f, in.min.y + 20.f), 0x40c040), "and it's in the middle of a room that's larger");
    }
    app.show("wide.png");
    {
        const t_shot shot(app);
        const t_rect at = app.find("wide.png")->shown, round = app.find("small.png")->shown;
        check(shot.is(at.min + t_vec2(50.f, 50.f), 0x2030e0) && shot.is(at.max - t_vec2(50.f, 50.f), 0xe06030) && shot.is(round.center(), 0x30c0ff) && memcmp(shot.at(round.min + t_vec2(2.f, 2.f)), shot.at(round.min + t_vec2(80.f, 2.f)), 3) == 0, "it shows, and what's behind it where nothing is");
    }
    check(app.click("Filled") && clicks == 1 && app.press(keys::tab) && app.press(keys::enter) && clicks == 2, "one can be a button, for the keyboard too");
    check(!app.disabled("Filled") && app.find("wide.png")->role == accessibility::e_role::image && app.find("Filled")->role == accessibility::e_role::button, "a screen reader is told which one that is, and what's on them");
}

// while they're read. off-screen that's waited for, but not in here

struct t_not_waiting {
    t_not_waiting() { pictures::wait_offscreen = false; }
    ~t_not_waiting() { pictures::wait_offscreen = true; }
};

struct t_busy { // all threads are, until it's gone
    std::atomic<int> begun = 0;
    std::atomic<bool> done = false;
    std::vector<t_loading<bool>> all;
    t_busy() {
        for (int i = 0; i < 4; i++)
            all.emplace_back([this] {
                begun++;
                done.wait(false);
                return true;
            });
        while (begun < clamp((int)std::thread::hardware_concurrency() - 1, 1, 4)) // that many there are, see loading.cpp
            std::this_thread::yield();
    }
    ~t_busy() {
        done = true;
        done.notify_all();
        for (t_loading<bool>& one : all)
            one.get();
    }
};

template<class F> static bool until(testing::t_app& app, const F& there) { // frames go on, for 5 seconds at most
    for (int i = 0; i < 2500; i++) {
        app.frames();
        if (there())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

static bool is_there(testing::t_app& app, const pictures::t_from& from, t_vec2 shown) {
    bool there = false;
    app.use([&] { there = pictures::get(from, shown).texture != nullptr; });
    return there;
}

static void meanwhile() {
    t_folder folder;
    const t_not_waiting not_waiting;
    wide = folder.make("wide.png", 800, 400, halves);
    across = 200.f;
    const auto page = [] { in_window([] { widgets::picture(wide, { across, 0.f }); widgets::button("After it"); }); };
    const int before = reading::count;
    t_bytes empty;
    {
        std::optional<t_busy> busy(std::in_place);
        t_page app(page);
        const float first = app.find("wide.png")->rect.height();
        empty = app.picture();
        busy.reset();
        const bool known = until(app, [&] { return is_size(app, "wide.png", 200.f, 100.f); });
        const bool there = until(app, [&] { return is_there(app, wide, { 200.f, 100.f }); });
        app.frames(2);
        const t_vec2 middle = app.find("wide.png")->shown.center() - t_vec2(50.f, 0.f);
        const t_shot soon(app);
        app.settle();
        const t_shot later(app);
        check(first == 150.f && known && there, "the window goes on while a picture is read");
        check(accessibility::reduced_motion == accessibility::on || (!soon.is(middle, 0x2030e0) && later.is(middle, 0x2030e0)), "it fades in");
        const int count = reading::count - before;
        app.frames(50);
        check(count == 1 && reading::count == before + 1 && later.is(middle, 0x2030e0), "and is only read once");

        for (across = 200.f; across < 780.f; across += 4.f) { // the window is being resized
            app.frames();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        const int resizing = reading::count - before - count;
        t_bytes wanted;
        {
            pictures::wait_offscreen = true;
            t_page other(page);
            wanted = other.picture();
            pictures::wait_offscreen = false;
        }
        const int read = reading::count;
        check(resizing <= 4, "one that's resized isn't read again for every size");
        check(until(app, [&] { return app.picture() == wanted; }) && wanted != empty && reading::count <= read + 1, "but it's as sharp as it can be in the end");
    }
}

static std::vector<std::string> many;

static void passing_by() { // a long list that's scrolled through quickly
    t_folder folder;
    const t_not_waiting not_waiting;
    many.clear();
    const t_bytes one = reading::bytes(file("420.jpg"));
    for (int i = 0; i < 60; i++)
        write(many.emplace_back(folder.at("photo " + std::to_string(i) + ".jpg")), one);
    t_page app([] {
        in_window([] {
            for (const std::string& path : many) {
                widgets::picture(path, { 96.f, 100.f }, { .how = widgets::picture_fills });
                core::layout(t_vec2(1.f, 300.f));
            }
        });
    });
    until(app, [&] { return is_there(app, many[0], { 134.f, 100.f }); });
    int before = 0, between = 0;
    {
        const t_busy busy;
        before = reading::count; // now that none is on its way anymore
        for (int i = 0; i < 40; i++)
            app.wheel("photo 0.jpg", -3.f), app.frames(2);
        app.show("photo 59.jpg");
        between = reading::count - before;
    }
    const bool last = until(app, [&] { return is_there(app, many[59], { 134.f, 100.f }); });
    check(last && between == 0 && reading::count - before <= 4, "what went by isn't read, so the ones that show are there sooner");

    // the memory they take
    const size_t budget = std::exchange(pictures::budget, size_t(96 * 72 * 4 * 5));
    std::vector<t_texture> all;
    pictures::wait_offscreen = true;
    for (int i = 0; i < 20; i++) {
        app.use([&] { all.push_back(pictures::get(many[i], { 96.f, 72.f }).texture); });
        app.frames();
    }
    app.frames(4);
    std::erase_if(all, [](t_texture texture) { return platform::texture_version(texture) == 0; });
    std::sort(all.begin(), all.end());
    const auto there = std::unique(all.begin(), all.end()) - all.begin(); // a new one can be where a freed one was
    const int read = reading::count;
    app.use([&] { pictures::get(many[19], { 96.f, 72.f }); });
    const bool kept = reading::count == read;
    app.use([&] { pictures::get(many[0], { 96.f, 72.f }); });
    check(there > 0 && there <= 6 && kept && reading::count == read + 1, "the ones that weren't shown for the longest time are freed, and read again when they're back");
    pictures::budget = budget;
}

static void two_sizes() {
    t_folder folder;
    wide = folder.make("wide.png", 800, 400, halves);
    const t_not_waiting not_waiting;
    const int before = reading::count;
    t_page app([] {
        in_window([] {
            widgets::picture(wide, { 80.f, 80.f }, { .name = "Small" });
            widgets::picture(wide, { 600.f, 600.f }, { .name = "Large" });
        });
    });
    t_texture small_one = nullptr, large = nullptr;
    const auto look = [&] { app.use([&] { small_one = pictures::get(wide, { 80.f, 40.f }).texture, large = pictures::get(wide, { 600.f, 300.f }).texture; }); };
    until(app, [&] { look(); return small_one && large && small_one != large; });
    for (int i = 0; i < 100; i++) {
        app.frames();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    look();
    check(reading::count == before + 2 && small_one && large && small_one != large, "the same one can be there in two sizes");
}

static void other_files() { // that weren't there, or change
    t_folder folder;
    wide = folder.at("later.png");
    static bool open = true;
    open = true;
    t_page app([] {
        in_window([] {
            if (open)
                widgets::picture(wide, { 200.f, 100.f }, { .name = "It" });
            widgets::text("Text");
        });
    });
    const t_vec2 middle = app.find("It")->shown.center() - t_vec2(30.f, 0.f);
    app.frames(2);
    const bool failed = !t_shot(app).is(middle, 0x2030e0);
    folder.make("later.png", 800, 400, halves);
    app.frames(2);
    const bool still = !t_shot(app).is(middle, 0x2030e0);
    open = false;
    app.settle();
    open = true;
    app.settle();
    check(failed && still && t_shot(app).is(middle, 0x2030e0), "a file that wasn't there is looked for again when it's shown the next time");

    const t_not_waiting not_waiting;
    folder.make("later.png", 400, 200, [](int, int) -> uint32_t { return 0xff20c020; });
    app.use([] { pictures::changed(wide); });
    bool always = true;
    const bool changed = until(app, [&] {
        const t_shot shot(app);
        always &= shot.is(middle, 0x2030e0) || shot.is(middle, 0x20c020);
        return shot.is(middle, 0x20c020);
    });
    check(changed && always, "one that changed is read again, and what it was shows until then");
    write(wide, { 'n', 'o' });
    app.use([] { pictures::changed(wide); });
    bool cant = false;
    until(app, [&] { app.use([&] { cant = pictures::get(wide).failed; }); return cant; });
    app.settle();
    check(cant && !t_shot(app).is(middle, 0x20c020), "also when it isn't a picture anymore");
}

static widgets::t_file given;

static void contents() { // of files that aren't on the computer
    given = { .name = "picture.png", .contents = reading::bytes(file("plain.png")) };
    clicks = 0;
    t_page app([] { in_window([] { clicks += widgets::picture(given, {}, { .button = true }); }); });
    const t_shot shot(app);
    const unsigned char* const first = shot.at(app.find("picture.png")->shown.min + t_vec2(24.f, 18.f));
    const bool shows = first[0] > 100 && first[1] < 90;
    app.click("picture.png");
    given.contents = reading::bytes(file("turned.jpg"));
    app.settle();
    check(is_size(app, "picture.png", 96.f, 72.f) && shows && clicks == 1, "one that was dropped or pasted shows without a file");
    given = { .path = file("420.jpg"), .name = "420.jpg" };
    app.settle();
    check(is_size(app, "420.jpg", 96.f, 72.f), "or from its file");
    given = { .name = "notes.txt", .contents = { 'a', 'b' } };
    app.settle();
    check(app.has("notes.txt"), "what isn't a picture shows its name");
}

static void in_a_text() { // of widgets::markdown()
    static std::string in, text;
    t_folder folder;
    in = folder.path;
    folder.make("a wide one.png", 300, 100, [](int, int) -> uint32_t { return 0xff2030e0; });
    std::filesystem::create_directory(path_of(folder.at("more")));
    folder.make("more/small.png", 50, 40, [](int, int) -> uint32_t { return 0xff20c020; });
    const t_bytes blue = resources::images::png(t_bytes(30 * 20 * 4, 0xff), 30, 20);
    resources::images::add("compiled in", blue.data(), (int)blue.size());
    text = "One ![wide](a%20wide%20one.png) and ![small](more/small.png?raw=true), ![own](<compiled in>)\n\n![missing](no.png) ![web](https://a.com/more/small.png) ![absolute](<" + folder.at("more/small.png") + ">)";
    t_page app([] { in_window([] { widgets::markdown("Text", text, { .pictures = pictures::in(in) }); }); });
    const auto counted = [&](uint32_t color) { // pixels
        const t_shot shot(app);
        int out = 0;
        for (int y = 0; y < (int)ui::size.y; y++)
            for (int x = 0; x < (int)ui::size.x; x++)
                out += shot.is(t_vec2((float)x, (float)y), color);
        return out;
    };
    const auto about = [&](uint32_t color, int size) { return abs(counted(color) - size) < 40; }; // round corners
    const auto link = [&](const char* says) { return app.has({ says, accessibility::e_role::link }); };
    until(app, [&] { return resources::images::get("compiled in").texture != nullptr; });
    app.settle();
    check(about(0x2030e0, 300 * 100) && about(0x20c020, 50 * 40) && !link("wide") && !link("small"), "a text shows the pictures that are files in its folder");
    check(about(0xffffff, 30 * 20) && !link("own"), "and the ones of the app by their names");
    check(link("missing") && link("web") && link("absolute"), "not what's somewhere else, that's a link");
    folder.make("a wide one.png", 150, 100, [](int, int) -> uint32_t { return 0xffe03020; });
    app.use([] { pictures::changed(utf8_of(path_of(in) / "a wide one.png")); });
    app.settle();
    check(about(0xe03020, 150 * 100), "one that has another size now gets another place");
}

static std::vector<widgets::t_file> attached;
static std::string typed;
static int opened = -1;

static void attachments() {
    t_folder folder;
    const std::string cat = folder.make("cat.png", 300, 200, [](int x, int) -> uint32_t { return x < 50 || x > 250 ? 0xff000000 : x < 150 ? 0xff2030e0 : 0xffe06030; }), broken = folder.at("broken.png");
    std::ofstream(path_of(broken)) << "this isn't one";
    const auto all = [&] { return std::vector<widgets::t_file> { { .path = cat }, { .path = "/home/x/the notes of the last meeting.txt" }, { .path = "/home/x/project", .folder = true }, { .path = broken }, { .name = "Makefile" } }; };
    attached = all();
    typed.clear();
    t_page app([] {
        in_window([] {
            if (const int i = widgets::attachments("Files", &attached); i >= 0)
                opened = i;
            widgets::text_box("Message", &typed);
            widgets::attachments("Sent", attached);
        });
    });
    app.settle();
    const auto kind = [&](const char* name) { const auto it = app.find(name); return it ? it->help : std::string("nothing"); };
    check(kind("cat.png") == "PNG" && kind("the notes of the last meeting.txt") == "TXT" && kind("project").empty() && kind("Makefile").empty() && kind("broken.png") == "PNG", "attached files have their name and kind");
    const float size = style::themes::active.attachment.size;
    check(is_size(app, "cat.png", size, size) && app.find("broken.png")->rect.width() > size * 1.5f && app.find("the notes of the last meeting.txt")->rect.width() <= style::themes::active.attachment.width, "a picture is a small one of itself, one that's broken only has its name");
    const t_shot shot(app);
    const t_rect rect = app.find("cat.png")->rect;
    check(shot.is(t_vec2(rect.min.x + size * 0.1f, rect.max.y - size * 0.3f), 0x2030e0) && shot.is(rect.max - t_vec2(size * 0.1f, size * 0.3f), 0xe06030), "of the middle of it");
    const testing::t_what sent = { "Sent", accessibility::e_role::list };
    check(app.find(sent) && app.find(sent)->count == 5 && !app.has("Remove Makefile 2"), "only the ones that can be changed can be taken away");

    app.click("the notes of the last meeting.txt");
    const bool second = std::exchange(opened, -1) == 1;
    app.click("Message");
    app.click("Remove cat.png");
    app.type("still here");
    check(second && opened == -1 && attached.size() == 4 && attached[0].name.empty() && typed == "still here", "a click opens one, its button takes it away and leaves the keyboard where it is");
    app.click("project");
    app.press(keys::right); // that shows where the keyboard is
    app.press(keys::del);
    const bool gone = attached.size() == 3 && attached[1].path == broken;
    app.press(keys::enter);
    const bool next = opened == 1;
    app.press(keys::del);
    app.press(keys::del);
    app.press(keys::backspace);
    check(gone && next && attached.empty(), "delete takes one away and goes on to the next, and from the last one to the one before it");
    app.settle();
    check(!app.has(sent), "without any there's nothing");

    attached = { { .path = cat }, { .name = "photo.png", .contents = reading::bytes(cat) }, { .name = "photo.png", .contents = reading::bytes(cat) } };
    app.settle();
    int apart = 0;
    app.use([&] {
        const accessibility::t_tree& tree = accessibility::tree();
        for (int i = 0; i < tree.count; i++)
            apart += tree.nodes[i].name == "photo.png" && tree.nodes[i].is_item && !tree.nodes[i].repeated;
    });
    app.click("photo.png");
    check(apart == 4 && opened == 1 && is_size(app, "photo.png", size, size), "the same one can be there twice, also when it isn't on the computer");
}

static float how_much = 0.f;

static void sending() {
    t_folder folder;
    wide = folder.make("wide.png", 800, 400, halves);
    static bool failed;
    static widgets::e_attachment what;
    failed = false, what = widgets::attachment_untouched;
    t_page app([] {
        in_window([] {
            const widgets::e_attachment now = widgets::attachment({ .path = wide }, { .about = "1.2 MB", .sent = how_much, .failed = failed });
            what = now ? now : what;
            widgets::attachment({ .name = "song.mp3" }, { .removable = true, .about = "3 MB", .sent = how_much, .failed = failed });
        });
    });
    const auto says = [&](const char* text) { return app.find("wide.png")->help == text && app.find("song.mp3")->help == std::string("3 MB") + (text + 6); };
    how_much = 0.4f;
    app.settle();
    check(says("1.2 MB, 40%"), "one that's being sent says how much of it was");
    const t_bytes begun = app.picture();
    how_much = 0.8f;
    app.settle();
    const bool more = app.picture() != begun;
    how_much = -1.f;
    app.frames(5);
    check(more && says("1.2 MB, Busy"), "or that it isn't known");
    how_much = 1.f, failed = true;
    app.settle();
    const t_bytes red = app.picture();
    const bool said = says("1.2 MB, Failed");
    failed = false;
    app.settle();
    app.click("wide.png");
    const bool clicked = what == widgets::attachment_clicked;
    check(said && red != app.picture() && says("1.2 MB") && clicked, "and once it's over nothing but that, unless it failed");
}

static void lost() {
    t_folder folder;
    wide = folder.make("wide.png", 800, 400, halves);
    t_page app([] { in_window([] { widgets::picture(wide, { 200.f, 100.f }); }); });
    const t_bytes before = app.picture();
    const int read = reading::count;
    app.use([] { platform::lose_device("trying it"); });
    app.settle();
    check(app.picture() == before && reading::count == read + 1, "after the graphics device was lost they're read again");
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    kinds();
    sideways();
    see_through();
    broken();
    shapes();
    meanwhile();
    passing_by();
    two_sizes();
    other_files();
    contents();
    in_a_text();
    attachments();
    sending();
    lost();
    return testing::finish();
}
