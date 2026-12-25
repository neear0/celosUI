#include <ui/testing/testing.h>
#include <cstring>
#include <filesystem>
#include <fstream>

// what an app gets from the system besides a window: files to open. it's there off-screen as well, but nothing comes from
// outside, the test is the user and the other programs. how the systems themselves do it is in window.cpp

using namespace celosia;
using testing::check;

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

static std::filesystem::path path_of(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }
static std::string text_of(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

struct t_folder { // that's gone after the test
    std::string path;
    t_folder() {
        const std::filesystem::path at = std::filesystem::temp_directory_path() / ("celosui_files_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(at);
        path = text_of(at);
    }
    ~t_folder() { std::filesystem::remove_all(path_of(path)); }
    std::string make(const std::string& name) const { // a file in there
        const std::string file = text_of(path_of(path) / path_of(name));
        std::ofstream(path_of(file)) << "something";
        return file;
    }
};

// files the user picks

static std::vector<std::string> opened;
static dialog::t_file_options how;

static void picking() {
    t_page app([] {
        in_window([] {
            if (widgets::button("Open"))
                dialog::open_file("picture", how);
            if (widgets::button("Save"))
                dialog::save_file("drawing", how);
            if (widgets::button("Folder"))
                dialog::open_folder("project", how);
            for (const char* const name : { "picture", "drawing", "project" }) {
                for (const std::string& path : dialog::picked(name))
                    opened.push_back(path);
                if (dialog::picking(name))
                    widgets::text("Waiting");
            }
        });
    });
    const auto asked = [&](const char* name) {
        std::shared_ptr<dialog::t_pick> out;
        app.use([&] { out = dialog::pick_of(name); });
        return out;
    };
    const auto took = [] { return std::exchange(opened, {}); };
    using t_paths = std::vector<std::string>;
    const t_folder folder;

    check(!asked("picture") && !app.has("Waiting"), "nothing is asked for on its own");
    how = { .title = "A picture", .kinds = { { "Pictures", "png jpg" }, { "Texts", "txt" } }, .several = true };
    app.click("Open");
    const auto first = asked("picture");
    check(first && first->what == dialog::t_pick::files && first->options.title == "A picture" && first->options.kinds.size() == 2 && first->options.several && app.has("Waiting"), "the system is asked for what the app wants");
    app.click("Open");
    check(asked("picture") == first, "once, however often it's clicked");
    const std::string one = folder.make("one.png"), two = folder.make("tw\xC3\xB6.png");
    app.pick("picture", { one, two });
    check(took() == t_paths { one, two } && !app.has("Waiting"), "what was picked arrives");
    app.frames(3);
    check(took().empty(), "once");

    app.click("Open");
    check(asked("picture") && asked("picture") != first && asked("picture")->options.folder == folder.path, "the next time starts where that was");
    app.pick("picture", {});
    check(took().empty() && !app.has("Waiting"), "nothing arrives when it's closed");
    how.folder = folder.path + "/other/..//more";
    app.click("Open");
    check(asked("picture")->options.folder == text_of(path_of(folder.path) / "more"), "or where the app wants it to, the system gets all of the path");
    app.pick("picture", {});

    how = { .kinds = { { "Pictures", "png jpg" }, { "Texts", "txt" } }, .name = "a drawing" };
    const auto saved = [&](const std::string& name, int kind = 0) { // what comes of it
        app.click("Save");
        dialog::answer(*asked("drawing"), { text_of(path_of(folder.path) / path_of(name)) }, kind);
        app.settle();
        const t_paths out = took();
        return out.size() == 1 ? text_of(path_of(out[0]).filename()) : "";
    };
    check(saved("new.jpg") == "new.jpg" && saved("new.bmp") == "new.bmp", "a file is saved with the name it was given");
    check(saved("new") == "new.png" && saved("new", 1) == "new.txt" && saved("version 1.2") == "version 1.2.png" && saved("new", 7) == "new.png", "an ending that was left out is the first one of its kind");
    check(saved("one") == "one", "but not when there's a file with that one, nobody asked about it");
    check(asked("drawing") == nullptr, "nothing is left of it");

    app.click("Folder");
    check(asked("project") && asked("project")->what == dialog::t_pick::folder, "folders can be picked too");
    app.pick("project", { folder.path });
    check(took() == t_paths { folder.path }, "and arrive the same way");
    app.click("Folder");
    check(asked("project")->options.folder == folder.path, "the next time starts in it");
    dialog::miss(*asked("project"));
    app.settle();
    check(took().empty() && !app.has("Waiting"), "without such a window in the system it's as if it was closed");

    t_page other([] { in_window([] { for (const std::string& path : dialog::picked("picture")) opened.push_back(path); }); });
    app.click("Open");
    other.settle();
    check(!opened.size() && asked("picture"), "another app doesn't get any of it");
    app.pick("picture", { one });
    other.settle();
    check(took() == t_paths { one }, "however long it takes");
}

static void addresses() {
    const auto both = [](const char* path, const char* address) { return platform::address_of(path) == address && platform::file_at(address) == path; };
#ifdef _WIN32
    check(both("C:\\a b", "file:///C:/a%20b") || platform::file_at("file:///C:/a%20b") == "C:/a b", "a file's address");
#else
    check(both("/home/ada/a picture.png", "file:///home/ada/a%20picture.png") && both("/\xC3\xBC & 100%/#1?.txt", "file:///%C3%BC%20%26%20100%25/%231%3F.txt"), "a file's address");
    check(platform::file_at("file://localhost/a%2fb") == "/a/b" && platform::file_at("file:/a") == "/a" && platform::file_at("file:///100%") == "/100%", "others write it in their own way");
#endif
    check(platform::file_at("https://example.com/a.png").empty() && platform::file_at("file://elsewhere/a").empty() && platform::file_at("file:///a%00b").empty() && platform::file_at("file://").empty() && platform::file_at("").empty(), "what isn't a file here is none");
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    picking();
    addresses();
    return testing::finish();
}
