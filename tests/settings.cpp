#include <ui/system/paths.h>
#include <ui/system/saved.h>
#include <ui/testing/testing.h>
#include <cfloat>
#include <climits>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#endif

using namespace celosia;
using testing::check;
namespace fs = std::filesystem;

template<class T> static bool comes_back(const T& value, const char* text = nullptr) { // the same out of a file, and that's how it's written there
    const std::string written = as_text::of(value);
    T out{};
    return as_text::is(written, &out) && variables::same(out, value) && written.find('\n') == std::string::npos && (!text || written == text);
}
template<class T> static bool refuses(const char* text) {
    T value{};
    const T before = value;
    return !as_text::is(text, &value) && variables::same(value, before);
}

enum class e_size : unsigned char { small_one, large_one = 200 };

static void values() {
    check(comes_back(true, "true") && comes_back(false, "false") && comes_back(-5, "-5") && comes_back(INT_MIN) && comes_back(ULLONG_MAX) && comes_back((unsigned char)200, "200"), "bools and whole numbers");
    check(comes_back(0.1f, "0.1") && comes_back(-0.f) && comes_back(FLT_MIN) && comes_back(-FLT_MAX) && comes_back(1.0 / 3.0) && comes_back(std::numeric_limits<float>::infinity()) && comes_back(std::numeric_limits<double>::quiet_NaN()), "numbers, to the last digit");
    check(comes_back(e_size::large_one, "200"), "enums are their number");
    check(comes_back(std::string("a \"text\"\\"), "\"a \\\"text\\\"\\\\\"") && comes_back(std::string("one\ntwo\r\n\tthree\x01\x7F")) && comes_back(std::string()) && comes_back(std::string("gr\xC3\xBC\xC3\x9F" "e # = \xF0\x9F\x98\x80")), "texts, whatever is in them");
    check(comes_back(t_vec2(12.f, -0.5f), "12 -0.5") && comes_back(t_vec4(1.f, 2.f, 3.f, 4.f), "1 2 3 4"), "positions");
    check(comes_back(t_color(255, 128, 0), "#FF8000") && comes_back(t_color(1, 2, 3, 4), "#01020304") && comes_back(t_color(0.123f, 0.5f, 2.f, 1.f), "0.123 0.5 2 1"), "colors, also those between two others");
    check(comes_back(std::vector<std::string> { "a", "", "b c" }, "\"a\" \"\" \"b c\"") && comes_back(std::vector<int> { 3, -1 }, "3 -1") && comes_back(std::vector<std::string>(), "none") && comes_back(std::vector<t_vec2> { { 1.f, 2.f }, { 3.f, 4.f } }, "1 2 3 4") &&
        comes_back(std::vector<bool> { true, false }, "true false") && comes_back(std::array<float, 3> { 1.f, 0.5f, 0.f }, "1 0.5 0"), "lists of them, also empty ones");
    check(refuses<bool>("yes") && refuses<bool>("true false") && refuses<int>("5.5") && refuses<int>("99999999999") && refuses<unsigned int>("-1") && refuses<float>("half") && refuses<float>("") && refuses<std::string>("open") && refuses<std::string>("\"open") &&
        refuses<std::string>("\"open\\\"") && refuses<t_vec2>("1") && refuses<t_vec2>("1 2 3") && refuses<t_color>("#12345") && refuses<t_color>("#12345G") && refuses<std::vector<int>>("1 two") && refuses<std::array<float, 3>>("1 2"), "what's something else changes nothing");

    std::mt19937 random(7);
    bool same = true;
    for (int i = 0; i < 3000; i++) { // anything in quotes comes back, and nothing crashes with it
        std::string text(random() % 12, ' '), junk(random() % 12, ' ');
        for (char& c : text) c = (char)random();
        for (char& c : junk) c = "\"\\x0A9 =#\n\r\t.-e"[random() % 15];
        same = same && comes_back(text);
        std::string left; bool on = false; float number = 0.f; t_vec2 pos; t_color color; std::vector<std::string> list; std::vector<float> numbers;
        as_text::is(junk, &left), as_text::is(junk, &on), as_text::is(junk, &number), as_text::is(junk, &pos), as_text::is(junk, &color), as_text::is(junk, &list), as_text::is(junk, &numbers);
        for (std::string_view all = junk; !all.empty();) as_text::read_line(as_text::take_line(all));
        std::string line;
        as_text::write_name(line, text);
        const as_text::t_line read = as_text::read_line((line += " = ") += junk = "1");
        same = same && read.there && read.name == text && read.value == "1";
    }
    check(same, "any text, and any name");
}

static void lines() {
    const auto with = [](std::string text, std::string_view name, const char* value) {
        const std::string now = value ? value : "";
        return saved::changed(std::move(text), name, value ? &now : nullptr);
    };
    check(with("", "volume", "1") == "volume = 1\n" && with("# mine\nvolume=0.5\nnew = 2\n", "volume", "1") == "# mine\nvolume = 1\nnew = 2\n" && with("a = 1", "b", "2") == "a = 1\nb = 2\n", "a line changes where it is, a new one is the last");
    check(with("a = 1\n\nwhat\n  a = 2 \nb = 3", "a", "4") == "a = 4\n\nwhat\nb = 3" && with("a = 1\nb = 3\n", "a", nullptr) == "b = 3\n" && with("b = 3\n", "a", nullptr) == "b = 3\n", "it's there once or not at all, and the others stay the way they are");
    check(with("\xEF\xBB\xBF" "a = 1\r\nb = 2\r\n", "a", "3") == "\xEF\xBB\xBF" "a = 3\r\nb = 2\r\n" && with("a = 1\r\n", "b", "2") == "a = 1\r\nb = 2\r\n", "windows' line ends stay windows'");
    check(with("\"a = b\" = 1\n#c = 1\n", "a = b", "2") == "\"a = b\" = 2\n#c = 1\n" && with("", "#c", "2") == "\"#c\" = 2\n" && with("a = b = c\n", "a", "\"d\"") == "a = \"d\"\n", "a name with other signs is in quotes");
}

static float volume;
static bool dark;
static e_size size_of_it;
static std::string about;
static std::vector<std::string> recent;

struct t_curve { // an app's own
    int from = 0, to = 10;
    bool operator==(const t_curve&) const = default;
};
static t_curve curve;

static void page() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    scroll_area::begin("all", core::available());
    widgets::slider_float("Volume", &volume, 0.f, 1.f, "%.2f");
    widgets::toggle("Dark", &dark);
    widgets::text_box("About", &about);
    scroll_area::end();
    window::end();
}

static void keep_all() {
    variables::keep("volume", &volume);
    variables::keep("dark", &dark);
    variables::keep("size", &size_of_it);
    variables::keep("about", &about);
    variables::keep("recent files", &recent);
    variables::keep("curve", &curve, [](const t_curve& curve) { return std::to_string(curve.from) + " to " + std::to_string(curve.to); }, [](std::string_view text, t_curve* curve) {
        return as_text::read(text, &curve->from) && as_text::take_word(text) == "to" && as_text::read(text, &curve->to);
    });
}

static void start() { // what an app does in main()
    volume = 0.5f, dark = false, size_of_it = e_size::small_one, about = "", recent = { "a.txt" }, curve = {};
    keep_all();
}

static void an_app() {
    std::string file;
    {
        testing::t_app app(page);
        app.use(start);
        app.settle();
        check(app.settings().empty() && volume == 0.5f, "nothing is written while nothing was set");
        app.set("Volume", 0.25);
        app.click("Dark");
        app.fill("About", "line \"one\"");
        app.use([] { size_of_it = e_size::large_one, recent.clear(), curve.to = 20; ui::redraw(); });
        app.settle();
        file = app.settings();
        check(file.find("volume = 0.25\n") != file.npos && file.find("dark = true\n") != file.npos && file.find("size = 200\n") != file.npos && file.find("about = \"line \\\"one\\\"\"\n") != file.npos && file.find("recent files = none\n") != file.npos && file.find("curve = 0 to 20\n") != file.npos,
            "what's set is written down");
        app.set("Volume", 0.5);
        check(app.settings().find("volume") == std::string::npos, "but not what's like it was at first");
    }
    testing::t_app again(page);
    again.settings(file + "\n# by hand\nother = 1\n");
    again.use(start);
    again.settle();
    check(volume == 0.25f && dark && size_of_it == e_size::large_one && about == "line \"one\"" && recent.empty() && curve == t_curve { 0, 20 } && again.value("About") == "line \"one\"", "it's there again the next time");
    again.use(keep_all);
    again.settle();
    check(volume == 0.25f && curve.to == 20 && again.settings().find("volume = 0.25\n") != std::string::npos, "saying it twice changes nothing");
    again.settle();
    static float moved = 0.f;
    again.use([] { volume = 0.8f; ui::redraw(); });
    again.settle();
    again.use([] { variables::keep("volume", &moved); });
    again.settle();
    check(moved == 0.8f && again.settings().find("volume = 0.8") != std::string::npos, "a value can go somewhere else");
    again.use([] { moved = 0.9f; variables::forget("volume"); moved = 0.1f; });
    again.settle();
    check(again.settings().find("volume = 0.9") != std::string::npos, "one that goes away before the app ends stays the way it was");
    again.use([] { variables::reset("dark"); });
    again.settle();
    const bool one = !dark && curve.to == 20;
    again.use([] { variables::reset(); });
    again.settle();
    check(one && about.empty() && recent.size() == 1 && curve == t_curve() && again.settings() == "volume = 0.9\n\n# by hand\nother = 1\n", "all of it can be like it was at first, what the app doesn't know stays");

    testing::t_app wrong(page);
    wrong.settings("volume = loud\ndark = true\ncurve = 5 or 6\n");
    std::cerr.setstate(std::ios::failbit); // it says so
    wrong.use(start);
    std::cerr.clear();
    wrong.settle();
    check(volume == 0.5f && dark && curve == t_curve(), "what can't be read is what it was at first");
    wrong.set("Volume", 1.0);
    check(wrong.settings().starts_with("volume = 1\n"), "until it's set again");
}

static void every_frame() { // for a page that has its values in itself
    static float width;
    width = 100.f;
    testing::t_app app([] {
        variables::keep("width", &width);
        page();
    });
    app.use([] { width = 150.f; ui::redraw(); });
    app.settle();
    check(app.settings() == "width = 150\n", "it can also be said in every frame");
    app.use([] { variables::forget("width"); }); // it points into this function
}

static void config() {
    testing::t_app app(page);
    app.use([] {
        variables::config::bools["left"] = true;
        variables::config::bools["right"] = false;
        variables::config::strings["name"] = "Ada";
        variables::config::ints["same name"] = 1;
        variables::config::floats["same name"] = 1.f;
        variables::keep_config();
    });
    app.settle();
    const bool nothing = app.settings().empty();
    app.use([] { std::swap(variables::config::bools["left"], variables::config::bools["right"]); ui::redraw(); });
    app.settle();
    check(nothing && app.settings().find("bools.left = false\n") != std::string::npos && app.settings().find("bools.right = true\n") != std::string::npos, "all of variables::config is kept, two that change places too");
    app.use([] {
        variables::config::ints["same name"] = 2;
        variables::config::vec2["a = b"] = { 1.f, 2.f };
        variables::config::strings["name"] += "!";
        ui::redraw();
    });
    app.settle();
    const std::string file = app.settings();
    check(file.find("ints.same name = 2\n") != file.npos && file.find("floats") == file.npos && file.find("\"vec2.a = b\" = 1 2\n") != file.npos && file.find("strings.name = \"Ada!\"\n") != file.npos, "each kind by itself");
    testing::t_app again(page);
    again.settings(file);
    again.use([] { variables::config::strings["name"] = "Ada"; variables::keep_config(); });
    bool there = false;
    again.use([&there] { there = !variables::config::bools["left"] && variables::config::bools["right"] && variables::config::ints["same name"] == 2 && variables::config::vec2["a = b"] == t_vec2(1.f, 2.f) && variables::config::strings["name"] == "Ada!"; });
    check(there, "and it's there again");
    again.use([] { variables::config::ints.clear(); variables::config::strings["name"] = "Ada"; ui::redraw(); });
    again.settle();
    check(again.settings().find("ints") == std::string::npos && again.settings().find("strings") == std::string::npos, "what's taken out or like at first isn't");
}

static std::string read(const fs::path& path) {
    std::string out;
    read_file(utf8_of(path), &out);
    return out;
}

struct t_locked { // a file that can't be read for a moment
    const fs::path path;
#ifdef _WIN32
    const HANDLE file;
    explicit t_locked(const fs::path& path) : path(path), file(CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr)) {}
    ~t_locked() { CloseHandle(file); }
#else
    const fs::perms before;
    explicit t_locked(const fs::path& path) : path(path), before(fs::status(path).permissions()) { fs::permissions(path, fs::perms::none); }
    ~t_locked() { fs::permissions(path, before); }
#endif
    bool works() const { return !std::ifstream(path); } // whoever is root reads everything
};

static void files() { // real ones
    const fs::path folder = fs::temp_directory_path() / ("celosui settings " + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())), file = folder / "app" / "settings.txt";
    platform::portable_folder = utf8_of(folder / "app");
    platform::app_name = "Checks";
    saved::in_memory(false);
    const auto settles = [&file](const std::string& text) { // it's written in the background
        for (int i = 0; i < 1000 && read(file).find(text) == std::string::npos; i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return read(file).find(text) != std::string::npos;
    };
    std::error_code error;
    {
        testing::t_app app(page);
        app.use(start);
        app.settle();
        check(!fs::exists(folder), "an app that saves nothing leaves nothing behind");
        app.set("Volume", 0.25);
        const bool waits = !fs::exists(file);
        check(waits && settles("volume = 0.25\n") && read(file).starts_with("# what's set in Checks.") && platform::own_folder(platform::for_settings) == utf8_of(folder / "app") && variables::settings_file() == utf8_of(file), "it's saved a moment later, in a folder of its own");
#ifndef _WIN32
        check(fs::status(file.parent_path()).permissions() == fs::perms::owner_all, "which is nobody else's");
        fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
#endif
        std::ofstream(file, std::ios::app | std::ios::binary) << "# another one\nother = 1\ndark = true\n"; // the app runs twice
        app.set("Volume", 0.3);
        app.use([] { variables::save(); });
        check(read(file).find("volume = 0.3\n# another one\nother = 1\ndark = true\n") != std::string::npos && std::distance(fs::directory_iterator(folder / "app"), {}) == 1, "right away when it has to be, and what somebody else wrote meanwhile stays");
#ifndef _WIN32
        check(fs::status(file).permissions() == (fs::perms::owner_read | fs::perms::owner_write), "who may read it stays the same");
        fs::rename(file, folder / "elsewhere");
        fs::create_symlink(folder / "elsewhere", file);
        app.set("Volume", 0.4);
        app.use([] { variables::save(); });
        check(fs::is_symlink(file) && read(folder / "elsewhere").find("volume = 0.4\n") != std::string::npos, "a link to it stays one");
#endif
        const std::string whole = read(file);
        bool locked = false;
        {
            const t_locked lock(file);
            locked = lock.works();
            app.set("Volume", 0.45);
            std::cerr.setstate(std::ios::failbit);
            if (locked)
                app.use([] { variables::save(); });
            std::cerr.clear();
        }
        if (locked) {
            const bool stays = read(file) == whole && std::distance(fs::directory_iterator(folder / "app"), {}) == 1;
            app.use([] { variables::save(); });
            check(stays && read(file).find("volume = 0.45\n") != std::string::npos, "one that can't be read just now stays the way it is, and gets what changed the next time");
        }
        app.use([] { volume = 0.6f; platform::end_parts(); }); // there's no frame after that
        check(read(file).find("volume = 0.6\n") != std::string::npos, "when the app ends all of it is there");
    }
    {
        testing::t_app again(page);
        again.use(start);
        check(volume == 0.6f && dark, "and it is the next time");
        again.settle();
        fs::remove_all(folder, error);
        std::ofstream(folder) << "a file"; // where the folder would be
        again.set("Volume", 0.7);
        std::cerr.setstate(std::ios::failbit);
        again.use([] { variables::save(); });
        std::cerr.clear();
        check(volume == 0.7f && read(folder) == "a file", "where nothing can be written the app goes on");
    }
    saved::in_memory(true);
    fs::remove_all(folder, error);

    platform::portable_folder = "data";
    const bool next_to_it = platform::folder_for(platform::for_cache) == tidy(own_program().parent_path() / "data" / "cache");
    platform::portable_folder.clear();
    platform::app_id = "com.example.checks";
#ifdef _WIN32
    const bool places = platform::folder_for(platform::for_settings).ends_with("AppData\\Roaming\\com.example.checks") && platform::folder_for(platform::for_cache).ends_with("AppData\\Local\\com.example.checks\\cache");
#else
    setenv("XDG_CONFIG_HOME", "/somewhere/config", 1);
    setenv("XDG_STATE_HOME", "relative/state", 1); // that isn't one
    setenv("HOME", "/home/somebody", 1);
    const bool places = platform::folder_for(platform::for_settings) == "/somewhere/config/com.example.checks" && platform::folder_for(platform::for_state) == "/home/somebody/.local/state/com.example.checks";
#endif
    check(next_to_it && places, "it's where the system wants it, or next to the program");
    platform::app_id.clear(), platform::app_name.clear();
    check(own_program().stem() == "celosui_settings_checks" && platform::id_of_app() == "celosui-settings-checks", "without a name it's the program's");
}

int main() {
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    values();
    lines();
    an_app();
    every_frame();
    config();
    files();
    return testing::finish();
}
