#include <ui/system/given.h>
#include <ui/system/starts.h>
#include <ui/testing/testing.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#endif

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
    app.pick("project", {});

    t_page other([] { in_window([] { for (const std::string& path : dialog::picked("picture")) opened.push_back(path); }); });
    app.click("Open");
    other.settle();
    check(!opened.size() && asked("picture"), "another app doesn't get any of it");
    app.pick("picture", { one });
    other.settle();
    check(took() == t_paths { one }, "however long it takes");
}

// celosui's own window for that, where the system has none

static void own_window() {
    t_folder folder;
    for (const char* const name : { "notes", "Photos", ".hidden" })
        std::filesystem::create_directory(path_of(folder.path) / name);
    const auto make = [&](const char* name, size_t size) {
        const std::string file = text_of((path_of(folder.path) / path_of(name)).make_preferred());
        std::ofstream(path_of(file), std::ios::binary) << std::string(size, 'x');
        return file;
    };
#ifdef _WIN32
    make("hidden.png", 5);
    SetFileAttributesW((path_of(folder.path) / "hidden.png").c_str(), FILE_ATTRIBUTE_HIDDEN);
    static constexpr const char hidden_too[] = ".hidden, notes, Photos*, hidden.png, photo 1.jpg, Photo 2.png, photo 10.PNG";
#else
    static constexpr const char hidden_too[] = ".hidden, notes, Photos*, photo 1.jpg, Photo 2.png, photo 10.PNG";
#endif
    const std::string two = make("Photo 2.png", 2500), ten = make("photo 10.PNG", 1200000), one = make("photo 1.jpg", 999), text = make("text.txt", 10), deep = make("Photos/deep \xC3\xBC.png", 3);
    t_page app([] {
        in_window([] {
            for (const char* const what : { "Open", "Save", "Folder" })
                if (widgets::button(what))
                    *what == 'O' ? dialog::open_file("files", how) : *what == 'S' ? dialog::save_file("files", how) : dialog::open_folder("files", how);
            for (const std::string& path : dialog::picked("files"))
                opened.push_back(path);
        });
    });
    const auto took = [] { return std::exchange(opened, {}); };
    using t_paths = std::vector<std::string>;
    const auto rows = [](testing::t_app& window) { // what's in the list, from the top. the picked ones with a *
        std::string out;
        window.use([&] {
            const accessibility::t_tree& tree = accessibility::tree();
            for (int i = 0; i < tree.count; i++)
                if (const accessibility::t_node& node = tree.nodes[i]; node.role == accessibility::e_role::option && node.count > 0)
                    out += (out.empty() ? "" : ", ") + node.name + (node.state & accessibility::state_picked ? "*" : "");
        });
        return out;
    };

    how = { .title = "Pick", .kinds = { { "Pictures", "png jpg" }, { "Everything", "" } }, .several = true, .folder = folder.path };
    app.click("Open");
    app.use([] { dialog::miss(*dialog::pick_of("files")); }); // like a desktop without a portal
    app.settle();
    testing::t_app& window = app.window("Pick##files");
    check(app.is_open("Pick##files") && rows(window) == "notes, Photos, photo 1.jpg, Photo 2.png, photo 10.PNG", "where the system has none there's one of celosui's own, with what fits in it");
    check(window.disabled("Open"), "nothing is picked in it yet");
    app.click("Open");
    window.click("photo 1.jpg");
    check(rows(window) == "notes, Photos, photo 1.jpg*, Photo 2.png, photo 10.PNG" && !window.disabled("Open"), "a click picks one");
    window.use([] { input::add_key(keys::shift, true); });
    window.click("photo 10.PNG");
    check(rows(window) == "notes, Photos, photo 1.jpg*, Photo 2.png*, photo 10.PNG*", "with shift all up to there");
    window.use([] { input::add_key(keys::shift, false), input::add_key(keys::control, true); });
    window.click("Photo 2.png");
    window.use([] { input::add_key(keys::control, false); });
    check(rows(window) == "notes, Photos, photo 1.jpg*, Photo 2.png, photo 10.PNG*", "with ctrl one more or less");
    window.click("Open");
    check(took() == t_paths { one, ten } && !app.is_open("Pick##files"), "they arrive like from the system's, and it's gone");

    dialog::own_file_window = true; // from here on right away
    app.click("Open");
    window.double_click("Photos");
    check(rows(window) == "deep \xC3\xBC.png" && window.has("Photos"), "a double click goes into a folder");
    window.click("The folder this one is in");
    check(rows(window) == "notes, Photos*, photo 1.jpg, Photo 2.png, photo 10.PNG", "and up again, where it came from is picked");
    window.click("Back");
    window.double_click("deep \xC3\xBC.png");
    check(took() == t_paths { deep }, "on a file it's done");

    app.click("Open");
    window.type("PHOTO 1");
    check(rows(window) == "photo 1.jpg*, photo 10.PNG", "what's typed finds something");
    window.press(keys::down);
    window.press(keys::enter);
    check(took() == t_paths { ten }, "the arrows go through it, and enter opens it");
    app.click("Open");
    window.type("PHOTOS");
    window.press(keys::enter);
    check(rows(window) == "deep \xC3\xBC.png" && window.value("Find").empty(), "a folder too");
    window.type("PNG u");
    check(rows(window) == "deep \xC3\xBC.png*", "several words in any order, and letters without their marks");
    window.fill("Find", "nothing");
    check(rows(window).empty(), "or nothing");
    window.fill("Find", "");
    window.press(keys::backspace);
    check(rows(window) == "notes, Photos*, photo 1.jpg, Photo 2.png, photo 10.PNG", "backspace leaves it");
    window.press('H', { keys::control });
    check(rows(window) == hidden_too, "ctrl+h shows what's hidden");
    window.press('H', { keys::control });
    window.click("Size");
    check(rows(window) == "notes, Photos*, photo 10.PNG, Photo 2.png, photo 1.jpg", "the largest ones come first after a click on that column");
    window.click("Size");
    window.click("Changed");
    window.click("Name");
    window.press(keys::down);
    window.press(keys::down, { keys::shift });
    check(rows(window) == "notes, Photos, photo 1.jpg*, Photo 2.png*, photo 10.PNG", "shift and the arrows pick more");
    window.press('A', { keys::control });
    check(rows(window) == "notes, Photos, photo 1.jpg*, Photo 2.png*, photo 10.PNG*", "ctrl+a all of them");
    window.click("Kind");
    window.click("Everything");
    check(rows(window) == "notes, Photos, photo 1.jpg*, Photo 2.png*, photo 10.PNG*, text.txt", "another kind");
    window.type(folder.path + "/Photos/");
    check(window.value("Find") == folder.path + "/Photos/", "what's typed goes to where something is found, wherever the keyboard was");
    check(rows(window).starts_with("notes, Photos, photo 1.jpg") && rows(window).ends_with(", text.txt"), "a path isn't found in here");
    window.press(keys::enter);
    check(rows(window) == "deep \xC3\xBC.png", "but it goes there");
    window.type(folder.path + "/nothing");
    window.press(keys::enter);
    check(window.has("There's no such place") && app.is_open("Pick##files"), "or says that there's no such place");
    window.press(keys::escape);
    window.press(keys::escape);
    check(!app.is_open("Pick##files") && took().empty(), "escape closes it");
    std::filesystem::remove_all(path_of(folder.path) / "Photos");
    app.click("Open");
    check(rows(window) == "notes, photo 1.jpg, Photo 2.png, photo 10.PNG", "it starts in a folder that's there");
    window.click("Cancel");
    check(took().empty(), "cancel picks nothing");

    how = { .kinds = { { "Pictures", "png jpg" }, { "Texts", "txt" } }, .folder = folder.path, .name = "new" };
    app.click("Save");
    testing::t_app& saving = app.window("Save a file##files");
    const testing::t_what name("Name", accessibility::e_role::text_box); // there's a column with that name too
    check(saving.value(name) == "new", "a file to save has a name to begin with");
    saving.press(keys::enter);
    check(took() == t_paths { text_of(path_of(folder.path) / "new.png") }, "enter saves it, with an ending");
    app.click("Save");
    saving.click("Photo 2.png");
    check(saving.value(name) == "Photo 2.png", "a click on one that's there takes its name");
    saving.click("Save");
    check(saving.has("Replace the file?") && took().empty(), "it isn't replaced without a question");
    saving.click("Cancel");
    check(app.is_open("Save a file##files") && took().empty(), "that can be answered with no");
    saving.click("Save");
    saving.click("Replace");
    check(took() == t_paths { two } && !app.is_open("Save a file##files"), "or yes");
    app.click("Save");
    saving.click("New folder");
    saving.type("a new one");
    saving.press(keys::enter);
    check(rows(saving).empty() && saving.has("a new one") && saving.has("There's nothing in this folder") && std::filesystem::is_directory(path_of(folder.path) / "a new one"), "a folder can be made for it");
    saving.fill(name, "deeper/x");
    saving.press(keys::enter);
    check(saving.has("There's no such place") && took().empty(), "not in one that isn't there");
    saving.fill(name, "../y.txt");
    saving.press(keys::enter);
    check(took() == t_paths { text_of(path_of(folder.path) / "y.txt") }, "a path can be typed there");
    app.click("Save");
    saving.fill(name, "~z.txt");
    saving.press(keys::enter);
    check(took() == t_paths { text_of(path_of(folder.path) / "~z.txt") }, "a name that begins with ~ isn't one");

    how = { .folder = folder.path };
    app.click("Folder");
    testing::t_app& folders = app.window("Open a folder##files");
    check(rows(folders) == "a new one, notes", "folders to pick, without the files");
    folders.click("Open");
    check(took() == t_paths { folder.path }, "the one it's in");
    app.click("Folder");
    folders.click("notes");
    folders.click("Open");
    check(took() == t_paths { text_of(path_of(folder.path) / "notes") }, "or one in there");
    app.click("Folder");
    app.use([] { windows::close("Open a folder##files"); });
    app.settle();
    check(took().empty() && !app.is_open("Open a folder##files"), "or none when it's closed");
    app.click("Folder");
    app.pick("files", { folder.path });
    check(took() == t_paths { folder.path } && !app.is_open("Open a folder##files"), "a test can answer for it too");
    dialog::own_file_window = false;
}

#ifndef _WIN32
static void places() { // the folders the user has, those of windows are in the tests on windows itself
    t_folder home;
    for (const char* const name : { ".config/gtk-3.0", "Bilder", "Dokumente", "a project" })
        std::filesystem::create_directories(path_of(home.path) / name);
    std::ofstream(path_of(home.path) / ".config/user-dirs.dirs") << "# made by xdg-user-dirs-update\nXDG_DESKTOP_DIR=\"$HOME/\"\nXDG_PICTURES_DIR=\"$HOME/Bilder\"\nXDG_MUSIC_DIR=\"$HOME/Musik\"\nXDG_DOCUMENTS_DIR=\"" << home.path << "/Dokumente\"\n";
    std::ofstream(path_of(home.path) / ".config/gtk-3.0/bookmarks") << "file://" << home.path << "/a%20project\nfile://" << home.path << "/Bilder The same\nfile:///usr Programs\nfile:///gone\nsftp://elsewhere/a\n";
    const char* const before = getenv("HOME"), * const settings = getenv("XDG_CONFIG_HOME");
    const std::string last = before ? before : "", last_settings = settings ? settings : "";
    setenv("HOME", home.path.c_str(), 1);
    unsetenv("XDG_CONFIG_HOME");
    dialog::own_file_window = true;
    t_page app([] {
        in_window([] {
            if (widgets::button("Open"))
                dialog::open_file("files");
            opened = dialog::picked("files");
        });
    });
    app.click("Open");
    testing::t_app& window = app.window("Open a file##files");
    std::string names;
    window.use([&] {
        const accessibility::t_tree& tree = accessibility::tree();
        for (int i = 0; i < tree.count; i++)
            if (tree.nodes[i].role == accessibility::e_role::option && tree.nodes[i].count == 0)
                names += names.empty() ? tree.nodes[i].name : std::string(", ") + tree.nodes[i].name;
    });
    check(names.starts_with("Home, Bilder, Dokumente, a project, Programs, Computer"), "the user's folders, by the names they have, and what's pinned in the file manager");
    window.click("a project");
    check(window.has("There's nothing in this folder"), "a click goes to one");
    window.type("~/Bilder/..");
    window.press(keys::enter);
    check(window.has("Dokumente") && window.disabled("Open") && window.value("Find").empty(), "~ is the user's own folder");
    window.press(keys::escape);
    dialog::own_file_window = false;
    before ? setenv("HOME", last.c_str(), 1) : unsetenv("HOME");
    if (settings)
        setenv("XDG_CONFIG_HOME", last_settings.c_str(), 1);
}
#endif

// files and pictures from other programs

static std::string message, plain, came; // came: to what, and what it was
static bool more, off;

static void take(const char* where, const std::vector<widgets::t_file>& files) {
    for (const widgets::t_file& file : files) {
        const bool fits = file.path.empty() ? file.contents.size() == 3 && file.contents[1] == 2 : file.contents.empty() && file.path.ends_with(file.name);
        came += (came.empty() ? "" : ", ") + std::string(where) + ": " + (fits ? file.name : "?") + (file.path.empty() ? " (new)" : "");
    }
}

static void given_files() {
    t_folder folder;
    const std::string cat = folder.make("cat.PNG"), note = folder.make("note \xC3\xBC.txt"), deep = text_of((path_of(folder.path) / "deep").make_preferred());
    std::filesystem::create_directory(path_of(deep));
    const std::vector<unsigned char> picture = { 1, 2, 3 };
    message = plain = came = "", more = off = false;
    t_page app([] {
        in_window([] {
            widgets::text_box("Message", &message);
            take("message", widgets::takes_files());
            widgets::text_box("Plain", &plain);
            {
                const widgets::disabled no(off);
                widgets::button("Pictures");
                take("pictures", widgets::takes_files({ .endings = "jpg png", .text = "Only pictures" }));
            }
            if (widgets::button("Settings"))
                dialog::open("Sure?");
            widgets::button("Folders");
            take("folders", widgets::takes_files({ .endings = "png", .folders = true }));
            if (more)
                take("window", widgets::takes_files({ .endings = "txt", .anywhere = true }));
            dialog::confirm("Sure?", "It's a question.");
            for (int i = 0; i < 40; i++)
                widgets::text("a line");
            widgets::button("Far down");
            take("far", widgets::takes_files());
        });
    });
    const auto took = [] { return std::exchange(came, {}); };

    const std::vector<unsigned char> before = app.picture();
    check(app.drag_over("Message", { { note } }) && app.picture() != before && took().empty(), "what's dragged over a widget that takes files shows that it can go there");
    const std::vector<unsigned char> over = app.picture();
    check(!app.drag_over("Plain", { { note } }) && app.picture() != before && app.picture() != over, "over another widget it only shows where it can");
    app.use([] { celosia::given::drag_ends(); });
    app.settle();
    check(app.picture() == before && took().empty(), "nothing is left of it when it's gone");
    check(app.drop("Message", { { note, cat } }) && took() == "message: note \xC3\xBC.txt, message: cat.PNG" && app.picture() == before && message.empty(), "dropped on it they arrive");
    app.settle();
    check(came.empty() && !app.drop("Plain", { { note } }) && came.empty(), "once, and not from where they aren't taken");
    check(app.drop("Pictures", { { note, cat, deep } }) && took() == "pictures: cat.PNG" && !app.drop("Pictures", { { note } }) && !app.drop("Message", { { deep } }) && came.empty(), "only the ones that fit");
    check(app.drop("Folders", { { deep, note } }) && took() == "folders: deep", "folders where they're wanted");
    check(app.drop("Message", { .contents = picture }) && took() == "message: picture.png (new)" && app.drop("Pictures", { .contents = picture }) && took() == "pictures: picture.png (new)", "a picture that isn't a file");
    check(!app.drop("Pictures", { .contents = picture, .name = "a.txt" }) && app.drop("Message", { .contents = picture, .name = "../..\\a?.txt" }) && took() == "message: a_.txt (new)" && app.drop("Message", { .contents = picture, .name = ".." }) && took() == "message: file (new)",
        "or any other file that isn't there yet, by a name that leads nowhere else");
    app.show("Far down");
    check(app.drop("Far down", { { note } }) && took() == "far: note \xC3\xBC.txt", "further down");
    app.show("Message");

    more = true;
    app.settle();
    check(app.drop("Message", { { note } }) && took() == "message: note \xC3\xBC.txt" && app.drop("Plain", { { note, cat } }) && took() == "window: note \xC3\xBC.txt", "all of the window can take them, but what's in it goes first");
    check(app.drop("Pictures", { { note } }) && took() == "window: note \xC3\xBC.txt", "with what it takes");
    app.click("Settings");
    check(!app.drop("OK", { { note } }) && came.empty(), "not while a question has to be answered");
    app.click("Cancel");
    off = true;
    app.settle();
    check(!app.drop("Pictures", { { cat } }) && came.empty(), "one that's disabled takes none");
    off = more = false;

    app.click("Message");
    app.type("a");
    app.paste({ { note } });
    check(took() == "message: note \xC3\xBC.txt" && message == "a", "files that are pasted arrive like that too, and not as a text");
    app.paste({ .contents = picture });
    check(took() == "message: picture.png (new)" && message == "a", "and so does a picture");
    app.use([] { platform::set_clipboard("b"); });
    app.press('V', { keys::control });
    check(came.empty() && message == "ab", "a text is one for the box");
    app.use([&] {
        given::offscreen = { .names = { "picture.png" }, .text = true };
        given::offscreen_file = picture;
    });
    app.press('V', { keys::control });
    check(came.empty() && message == "abb", "also when there's a picture of it");
    app.click("Plain");
    app.paste({ { note } });
    check(came.empty() && plain == note, "a box that takes no files gets their paths as text");
    app.click("Pictures");
    app.paste({ { cat } });
    const std::string first = took();
    app.press(keys::insert, { keys::shift });
    check(first == "pictures: cat.PNG" && took() == first, "a widget that has the keyboard");
    app.paste({ { note } });
    more = true;
    app.settle();
    check(came.empty(), "what doesn't fit isn't");
    app.click("Settings");
    app.click("Cancel");
    app.paste({ { note } });
    check(took() == "window: note \xC3\xBC.txt", "the window takes it from wherever the keyboard is");
    app.click("Plain");
    plain.clear();
    app.paste({ { note } });
    check(came.empty() && plain == note, "but not from a text box");
    more = false;

    const auto slow = std::make_shared<celosia::given::t_contents>();
    app.use([&, at = app.find("Message")->shown.center()] {
        celosia::given::drag(at, { .names = { "a.jpg", "b.pdf", "c.jpg" } });
        celosia::given::drop(slow);
    });
    app.settle();
    const bool waits = came.empty();
    slow->files = { picture, picture, {} };
    slow->there = true;
    app.settle();
    check(waits && took() == "message: a.jpg (new), message: b.pdf (new)", "those that take a while come when they're there, and one that never does isn't there");
    app.use([&, at = app.find("Pictures")->shown.center()] {
        celosia::given::drag(at, { .names = { "b.pdf", "c.jpg" } });
        celosia::given::drop(slow);
    });
    slow->files = { { 4 }, picture };
    app.settle();
    check(took() == "pictures: c.jpg (new)", "each with what's in it");
    more = true;
    app.settle();
    app.use([&, at = app.find("Plain")->shown.center()] {
        celosia::given::drag(at, { .names = { "a.txt" } });
        celosia::given::drop(slow);
    });
    more = false;
    app.settle();
    check(came.empty(), "nothing arrives where nothing is anymore");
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

// what the app has outside of its window

static std::string heard;
static std::string took() { return std::exchange(heard, {}); }

static void notices() {
    t_page app([] {
        in_window([] {
            if (widgets::button("Build"))
                platform::notify("build", { .title = "The build failed", .text = "3 tests are red", .buttons = { "Show them", "Try again" } });
            if (const int button = platform::answered("build"); button != -1)
                heard += "build " + std::to_string(button);
            if (platform::answered("mail") == platform::the_notice)
                heard += "mail";
        });
    });
    app.click("Build");
    const platform::t_notice* const notice = app.notice("build");
    check(notice && notice->title == "The build failed" && notice->text == "3 tests are red" && notice->buttons.size() == 2 && !app.notice("mail") && took().empty(), "a notification has what the app gave it");
    app.click_notice("build", 1);
    check(took() == "build 1" && !app.notice("build"), "the button that's clicked arrives, and it's gone");
    app.frames(3);
    check(took().empty(), "it does once");
    app.click("Build");
    app.click_notice("build");
    check(took() == "build 100", "a click on the rest of it is one too");
    app.click("Build");
    app.use([] { platform::notify("build", { .title = "It's built" }); });
    check(app.notice("build") && app.notice("build")->title == "It's built" && app.notice("build")->buttons.empty(), "another one by its name takes its place");
    app.use([] { platform::take_back("build"); });
    check(!app.notice("build"), "until it's taken back");

    std::thread([] { platform::notify("mail", { .title = "Ada" }); }).join();
    app.settle();
    check(app.notice("mail") && app.notice("mail")->title == "Ada", "other threads can send one");
    app.click_notice("mail");
    check(took() == "mail", "and the app hears of it as always");
    std::thread([] {
        platform::notify("mail", { .title = "Ada again" });
        platform::take_back("mail");
    }).join();
    app.settle();
    check(!app.notice("mail"), "or take it back");
}

static void calls() { // from other threads
    static int called;
    static bool here;
    called = 0;
    t_page app([] { in_window([] { widgets::text(("Called " + std::to_string(called)).c_str()); }); });
    std::thread([] {
        ui::call([] {
            called++;
            here = ui::its_thread;
            ui::call([] { called += 10; });
        });
    }).join();
    check(called == 0, "nothing's called in between");
    app.frames(1);
    check(called == 1 && here && app.has("Called 1"), "it's called on the ui's thread, right before a frame");
    app.frames(1);
    check(called == 11 && app.has("Called 11"), "what that calls for comes before the next one");
}

static void icons() {
    using t_bytes = std::vector<unsigned char>;
    const platform::t_icon icon({ 255, 0, 0, 255, 0, 0, 255, 255, 0, 255, 0, 0, 255, 255, 255, 255 }, 2, 2);
    const platform::t_icon tiny = icon.sized(1), same = icon.sized(2), large = icon.sized(64);
    check(tiny.width == 1 && tiny.height == 1 && tiny.rgba == t_bytes { 170, 85, 170, 191 }, "a smaller icon is the average of the larger one, without what can't be seen of it");
    check(same.rgba == t_bytes { 255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 0, 0, 255, 255, 255, 255 } && large.width == 2, "it's never larger than its picture");
    const platform::t_icon wide = platform::t_icon(t_bytes(4 * 2 * 4, 255), 4, 2).sized(4);
    check(wide.width == 4 && wide.height == 4 && wide.rgba[3] == 0 && wide.rgba[4 * 4 + 3] == 255 && wide.rgba[3 * 4 * 4 + 3] == 0, "one that's wider than high is in the middle of a square");
    check(platform::t_icon().sized(16).rgba.empty() && platform::t_icon((const unsigned char*)"no picture", 10).sized(16).rgba.empty(), "and none stays none");
}

static bool unsaved;

static void closing() {
    static bool asks;
    static const auto draw = [] {
        if (asks && platform::stay_open(unsaved))
            dialog::open("Close without saving?");
        if (dialog::confirm("Close without saving?", "What you wrote is lost then.", "Close"))
            platform::close();
    };
    const auto closed = [](testing::t_app& app) {
        bool out = false;
        app.use([&out] { out = platform::closed(); });
        return out;
    };
    asks = unsaved = true;
    t_page app([] {
        in_window([] {
            draw();
            if (widgets::button("Another"))
                windows::open("Another", { 400.f, 300.f }, [] { in_window(draw); });
        });
    });
    check(!app.close() && app.has("Close without saving?") && !closed(app), "a window with something to lose stays open and can ask");
    app.click("Cancel");
    check(!closed(app) && !app.has("Close without saving?"), "it stays when the user wants it to");
    app.close();
    app.click({ "Close", accessibility::e_role::button });
    check(closed(app), "or goes");

    t_page other([] {
        in_window([] {
            draw();
            if (widgets::button("Another"))
                windows::open("Another", { 400.f, 300.f }, [] { in_window(draw); });
        });
    });
    other.click("Another");
    testing::t_app& another = other.window("Another");
    check(!another.close() && another.has("Close without saving?") && !other.has("Close without saving?") && other.is_open("Another"), "each window asks for itself");
    another.click({ "Close", accessibility::e_role::button });
    check(!other.is_open("Another") && !closed(other), "and closes alone");
    unsaved = false;
    other.click("Another");
    check(another.close() && !other.is_open("Another"), "with nothing to lose it closes at once");
    asks = false, unsaved = true;
    other.settle();
    check(other.close() && closed(other), "and when nobody asks");
}

static bool has_icon, paused;
static int level, messages;

static std::string written(const platform::t_tray_look* look) { // its menu
    std::string out;
    for (const menu::t_entry& entry : look ? look->entries : std::vector<menu::t_entry>()) {
        out += (out.empty() ? "" : ", ") + std::string((size_t)entry.level, '>') + (entry.line ? "-" : entry.label) + (entry.shortcut.empty() ? "" : " " + entry.shortcut);
        out += std::string(entry.checked ? " on" : "") + (entry.enabled ? "" : " off") + (entry.opens ? ":" : "");
    }
    return out;
}

static void tray() {
    paused = has_icon = false;
    level = 1, messages = 0;
    t_page app([] {
        in_window([] {
            widgets::text(paused ? "Paused" : "Runs");
            if (widgets::button("Another"))
                windows::open("Another", { 400.f, 300.f }, [] { in_window([] { widgets::button(platform::has_tray() ? "Something" : "No icon"); }); });
        });
        if (!has_icon)
            return;
        const std::string tip = std::to_string(messages) + " messages";
        const bool clicked = platform::tray({ .tip = tip.c_str(), .keeps_running = true }, [] {
            if (menu::item("Show"))
                platform::show();
            if (menu::item("Pause", "Ctrl+P", paused))
                paused = !paused;
            if (menu::sub("Level##of it")) {
                for (int i = 0; i < 3; i++)
                    if (menu::item(("Level " + std::to_string(i)).c_str(), nullptr, level == i))
                        level = i;
                if (menu::sub("More")) {
                    if (menu::item("The end"))
                        heard += "the end";
                    menu::end();
                }
                menu::end();
            }
            menu::separator();
            if (menu::item("Never", nullptr, false, false))
                heard += "never";
            if (menu::item("Quit"))
                platform::close();
        });
        if (clicked) {
            heard += "clicked";
            platform::show();
        }
    });
    const auto is = [&app](bool (*what)()) {
        bool out = false;
        app.use([&] { out = what(); });
        return out;
    };
    check(!app.tray() && !is(platform::has_tray), "there's no icon next to the clock on its own");
    has_icon = true;
    app.settle();
    check(app.tray() && app.tray()->tip == "0 messages" && is(platform::has_tray), "there is while it's asked for");
    check(written(app.tray()) == "Show, Pause Ctrl+P, Level:, >Level 0, >Level 1 on, >Level 2, >More:, >>The end, -, Never off, Quit", "its menu is written like any other one");
    const platform::t_tray_look* const before = app.tray();
    app.frames(5);
    check(app.tray() == before, "the system is only told when something changes");
    app.pick_in_tray("Pause");
    check(paused && app.has("Paused") && written(app.tray()).starts_with("Show, Pause Ctrl+P on,") && took().empty(), "what's picked in it happens, and shows in it");
    app.pick_in_tray("Level 2");
    app.pick_in_tray("The end");
    check(level == 2 && written(app.tray()).find("Level 1, >Level 2 on") != std::string::npos && took() == "the end", "in a menu inside of it too");
    app.use([before] {
        for (const menu::t_entry& entry : platform::tray_look()->entries)
            if (entry.label == "Never")
                platform::tray_picked(entry.id);
    });
    app.settle();
    messages = 3;
    app.settle();
    check(took().empty() && app.tray()->tip == "3 messages", "what can't be picked isn't");
    app.click_tray();
    check(took() == "clicked" && !is(platform::hidden), "a click arrives");

    app.click("Another");
    check(app.tray() && app.is_open("Another") && app.window("Another").has("Something"), "another window's frames don't take it away, and know about it");
    check(!app.close() && is(platform::hidden) && !is(platform::closed), "closing the window hides it");
    app.pick_in_tray("Pause");
    app.frames(3);
    check(!paused && is(platform::hidden) && app.tray(), "the app goes on");
    app.click_tray();
    check(!is(platform::hidden) && app.has("Runs") && app.window("Another").has("Something"), "until it's shown again");
    app.close();
    app.pick_in_tray("Show");
    check(!is(platform::hidden) && took() == "clicked", "from the menu too");
    check(app.window("Another").close() && !app.is_open("Another"), "another window of the app closes as always");
    app.pick_in_tray("Quit");
    check(is(platform::closed), "and the menu can end the app");

    t_page other([] {
        in_window([] {});
        if (has_icon)
            platform::tray();
    });
    check(other.tray() && other.tray()->entries.empty() && other.tray()->icon.rgba.empty(), "without a menu there's only the icon");
    static const platform::t_icon icon({ 255, 0, 0, 255 }, 1, 1);
    t_page red([] {
        in_window([] {});
        if (has_icon)
            platform::tray({ .icon = &icon, .tip = "red" });
    });
    check(red.tray()->icon.rgba == icon.rgba, "of its own");
    check(red.close(), "the window closes with it unless the app wants to go on");
    has_icon = false;
    red.settle();
    check(!red.tray(), "it's gone when it isn't asked for anymore");
}

// keys

static bool same_written(std::initializer_list<const char*> all) {
    for (const char* text : all)
        if (shortcuts::written(shortcuts::read(text)) != text) {
            printf("        %s became %s\n", text, shortcuts::written(shortcuts::read(text)).c_str());
            return false;
        }
    return true;
}

static void written_keys() {
    check(same_written({ "Ctrl+S", "Ctrl+Shift+F5", "Alt+Left", "Ctrl++", "Ctrl+Alt+Shift+K", "F24", "K", "5", "+", "Ctrl+,", "Page Up", "Num 5", "Ctrl+Num +", "Shift+Num .", "Ctrl+\xC3\x96", "\xD0\x96", "Esc", "Alt+Enter", "Del" }), "shortcuts are read the way they're written");
    check(same_written({ (std::string(shortcuts::words.super) + "+Space").c_str() }) && shortcuts::read("super+space") == shortcuts::read("Win + Space") && shortcuts::read("super+space").super, "the windows key has two names");
    const auto becomes = [](const char* text, const char* to) { return shortcuts::written(shortcuts::read(text)) == to; };
    check(becomes("ctrl + s", "Ctrl+S") && becomes("CONTROL+shift+delete", "Ctrl+Shift+Del") && becomes(" Return ", "Enter") && becomes("pgup", "Page Up") && becomes("Shift+Ctrl+Escape", "Ctrl+Shift+Esc") && becomes("ctrl+\xC3\xB6", "Ctrl+\xC3\x96") && becomes("numpad0", "Num 0"),
        "and in the other ways they're usually written");
    bool none = true;
    for (const char* text : { "", " ", "Ctrl", "Ctrl+", "Hyper+K", "KK", "F0", "F25", "Ctrl+Shift", "S+Ctrl", "Num", "Num 55", "\xC3", "Ctrl+Ctrl" })
        none &= shortcuts::read(text).empty() && shortcuts::written(shortcuts::read(text)).empty();
    check(none, "what isn't one is none");
    const shortcuts::t_words before = std::exchange(shortcuts::words, { .control = "Strg", .shift = "Umschalt", .del = "Entf", .number = "Ziffernblock" });
    check(becomes("Ctrl+Shift+Del", "Strg+Umschalt+Entf") && same_written({ "Strg+Umschalt+Entf", "Strg+Ziffernblock +", "Ziffernblock 1" }), "they can be in another language");
    shortcuts::words = before;
}

static std::string name; // typed

static void short_ways() { // input::shortcut()
    static bool boxes, buttons, repeats;
    boxes = buttons = repeats = false;
    name.clear();
    t_page app([] {
        in_window([] {
            for (const char* keys : { "Ctrl+S", "Ctrl+Shift+S", "F5", "K", "Space", "Left", "Tab", "Ctrl+Z", "Ctrl+Enter", "Ctrl++", "Ctrl+-", "Ctrl+0", "Ctrl+Alt+Q", "Alt+Q", "Del", "Shift+F5" })
                if (input::shortcut(keys, repeats))
                    heard += heard.empty() ? keys : std::string(" ") + keys;
            if (input::shortcut("/"))
                core::edit(core::id("Name"));
            if (buttons && widgets::button("Press"))
                heard += "pressed";
            if (boxes)
                widgets::text_box("Name", &name);
            if (dialog::begin("Sure?")) {
                if (input::shortcut("Ctrl+D"))
                    heard += "in the dialog";
                widgets::text("Really?");
                dialog::end();
            }
        });
    });
    app.press("Ctrl+S");
    const bool once = took() == "Ctrl+S";
    app.press("Ctrl+Shift+S");
    app.press("F5");
    app.press("K");
    check(once && took() == "Ctrl+Shift+S F5 K", "a shortcut is heard when exactly its keys are pressed");
    app.press("Ctrl++");
    app.press("Ctrl+=");
    app.press(keys::pad_0 + 11, { keys::control });
    app.press("Ctrl+-");
    app.press(keys::pad_0, { keys::control });
    check(took() == "Ctrl++ Ctrl++ Ctrl+- Ctrl+0", "signs are, wherever they are and whether they need shift, on the number pad too");

    const auto hold = [&app] {
        for (int i = 0; i < 4; i++) {
            app.use([] { input::add_key('K', true); });
            app.frames(1);
        }
        app.use([] { input::add_key('K', false); });
        app.settle();
    };
    hold();
    const bool one = took() == "K";
    repeats = true;
    hold();
    check(one && took() == "K K K K", "held they're heard once, or again and again");
    repeats = false;

    app.use([] {
        for (const int key : { (int)keys::control, (int)keys::alt, (int)'Q' })
            input::add_key(key, true);
        input::add_char('@');
        for (const int key : { (int)'Q', (int)keys::alt, (int)keys::control })
            input::add_key(key, false);
    });
    app.settle();
    const bool typed = took().empty();
    app.press("Alt+Q");
    app.press("Ctrl+Alt+Q");
    check(typed && took() == "Alt+Q Ctrl+Alt+Q", "what's typed with altgr isn't one");

    boxes = true;
    app.settle();
    app.click("Name");
    app.type("k");
    for (const char* keys : { "K", "Left", "Space", "Del", "Ctrl+Z", "Ctrl+Enter", "Ctrl+S", "F5", "Shift+F5", "Alt+Q" })
        app.press(keys);
    check(name == "k" && took() == "Ctrl+S F5 Shift+F5 Alt+Q", "while something is typed the text box has the ones that it needs");
    app.press("Tab");
    app.settle();
    app.press(keys::escape);
    app.use([] {
        input::add_key(0xBF, true);
        input::add_char('/');
        input::add_key(0xBF, false);
    });
    app.settle();
    app.type("found");
    check(name == "found", "one can go to a text box, and isn't typed into it");
    boxes = false;
    buttons = true;
    app.settle();
    took();
    app.click("Press");
    const bool pressed = took() == "pressed";
    app.press("Space");
    const bool heard_it = took() == "Space";
    app.press("Tab"); // the ring shows
    app.press("Space");
    check(pressed && heard_it && took() == "pressed", "space and the arrows are for what the keyboard is on, once that shows");

    app.press(keys::escape);
    app.use([] { dialog::open("Sure?"); });
    app.settle();
    app.press("Ctrl+S");
    app.press("Ctrl+D");
    const bool only = took() == "in the dialog";
    app.press(keys::escape);
    app.press("Ctrl+S");
    app.press("Ctrl+D");
    check(only && took() == "Ctrl+S", "nothing under a dialog hears of them");
}

static bool shows_it, asks;
static std::string chosen;

static void hotkeys() { // while another program is in front
    asks = true;
    shows_it = false;
    t_page app([] {
        in_window([] {
            widgets::text("The window");
            if (widgets::button("Another"))
                windows::open("Another", { 400.f, 300.f }, [] {
                    in_window([] { widgets::button("Something"); });
                    if (platform::hotkey("Ctrl+Alt+J"))
                        heard += "another";
                });
        });
        if (asks && platform::hotkey("Ctrl+Alt+K", "Show the window"))
            platform::show();
        if (platform::hotkey("Ctrl+Alt+M"))
            heard += "quiet";
    });
    const auto listens = [&app](const char* keys) {
        bool out = false;
        app.use([&] { out = platform::hotkey_pressed(platform::id_of_keys(shortcuts::read(keys))); });
        app.settle();
        return out;
    };
    const auto is_hidden = [&app] {
        bool out = false;
        app.use([&] { out = platform::hidden(); });
        return out;
    };
    app.use([] { platform::hide(); });
    app.settle();
    const bool hidden = is_hidden();
    app.hotkey("ctrl+alt+k");
    check(hidden && !is_hidden(), "keys that are pressed elsewhere bring the window back");
    app.hotkey("Ctrl+Alt+M");
    app.frames(3);
    check(took() == "quiet", "they're heard once");
    app.press("Ctrl+Alt+M");
    check(took().empty() && !listens("Ctrl+M"), "others aren't");
    app.click("Another");
    check(listens("Ctrl+Alt+J") && took() == "another" && listens("Ctrl+Alt+K"), "each window can have some");
    app.window("Another").close();
    app.frames(3);
    check(!listens("Ctrl+Alt+J") && listens("Ctrl+Alt+K"), "until it's closed");
    asks = false;
    app.frames(3);
    check(!listens("Ctrl+Alt+K") && listens("Ctrl+Alt+M") && took() == "quiet", "or doesn't ask for them anymore");

    asks = true;
    app.settle();
    bool works = true, still = false;
    app.use([&] {
        platform::hotkey_works(platform::id_of_keys(shortcuts::read("Ctrl+Alt+K")), false);
        works = platform::hotkey("Ctrl+Alt+K").works;
        still = platform::hotkey("Ctrl+Alt+M").works;
    });
    check(!works && still, "the app knows when another program has them");
}

static void picked_keys() { // widgets::shortcut()
    chosen = "Ctrl+Alt+K";
    asks = false; // letters too
    t_page app([] {
        in_window([] {
            if (input::shortcut("Ctrl+S"))
                heard += "saved";
            if (widgets::shortcut("Show the window", &chosen, { .plain = asks }))
                heard += "picked";
            widgets::button("Something else");
        });
        if (platform::hotkey(chosen))
            heard += "shown";
    });
    check(app.value("Show the window") == "Ctrl+Alt+K", "the keys show");
    app.click("Show the window");
    app.press("K");
    app.press(keys::control);
    const bool waits = chosen == "Ctrl+Alt+K" && took().empty();
    app.press("Ctrl+S");
    check(waits && chosen == "Ctrl+S" && took() == "picked" && app.value("Show the window") == "Ctrl+S", "the next ones that are pressed are picked, and do nothing else");
    app.press("Ctrl+S");
    check(took() == "saved", "then they do what they always do");
    app.press("Ctrl+D");
    check(chosen == "Ctrl+S", "only one is picked");

    app.click("Show the window");
    app.use([] { input::add_key(keys::control, true); input::add_key(keys::shift, true); });
    app.settle();
    check(app.value("Show the window") == "Ctrl+Shift+", "the ones that are held show already");
    app.use([] { platform::hotkey_pressed(platform::id_of_keys(shortcuts::read("Ctrl+S"))); });
    app.settle();
    const bool quiet = took().empty();
    app.use([] { input::add_key(0xBC, true); });
    app.settle();
    const bool sign = chosen == "Ctrl+Shift+,";
    app.use([] { platform::hotkey_pressed(platform::id_of_keys(shortcuts::read("Ctrl+Shift+,"))); });
    app.settle();
    const bool held = took() == "picked";
    app.use([] { for (const int key : { 0xBC, (int)keys::shift, (int)keys::control }) input::add_key(key, false); });
    app.settle();
    app.hotkey("Ctrl+Shift+,");
    check(quiet && sign && held && took() == "shown", "hotkeys are quiet until all of them are up again");

    app.click("Show the window");
    app.press(keys::escape);
    const bool kept = chosen == "Ctrl+Shift+,";
    app.click("Show the window");
    app.click("Something else");
    app.press("Ctrl+E");
    check(kept && chosen == "Ctrl+Shift+,", "escape or a click elsewhere leaves them as they are");
    app.click("Show the window");
    app.press(keys::backspace);
    check(chosen.empty() && took() == "picked", "backspace is for none");
    asks = true;
    app.click("Show the window");
    app.press("K");
    check(chosen == "K", "letters are picked when they may be");
}

static void started() { // again, while the app runs
    static std::vector<std::string> files;
    static int times;
    files.clear(), times = 0;
    t_page app([] {
        for (const std::string& path : platform::started_with())
            files.push_back(path);
        times += platform::started_again();
        in_window([] { widgets::text((std::to_string(files.size()) + " files").c_str()); });
    });
    check(files.empty() && times == 0, "a test isn't started with anything");
    app.start_again({ "a.png", "b.png" });
    check(files == std::vector<std::string> { "a.png", "b.png" } && times == 1 && app.has("2 files"), "what the app is started with while it runs goes there, once");
    app.start_again();
    check(files.size() == 2 && times == 2, "it knows about that also when it's nothing");

    // through the system, this program is both of them
    const std::string name = "celosui-checks-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto says = [](std::string what) { return [what = std::move(what)] { return what; }; };
    check(!starts::tell(name, says("nobody hears this")), "the first one is alone");
    std::string all(1, '\0');
    for (int i = 0; i < 20000; i++) // a megabyte, somebody opens a folder full of files with it
        all += "/home/somebody/a folder with a long name/a picture " + std::to_string(i) + ".png" + '\0';
    check(starts::tell(name, says(all)) && starts::tell(name, says(std::string("\0one more\0", 10))), "the next ones find it");
    for (int i = 0; i < 1000 && files.size() < 20003; i++) { // another thread hears it, and has answered before it's there
        app.frames(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    app.frames(1);
    check(files.size() == 20003 && files[2].ends_with("picture 0.png") && files[20001].ends_with("picture 19999.png") && files.back() == "one more" && times > 2, "and what they were started with arrives");
    check(!starts::tell(name + "2", says("nor this")) && files.size() == 20003, "one with another name is another app");
    platform::end_parts();
    check(!starts::tell(name, says("nor this")), "once it ends the name is free again");
    platform::end_parts();
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    check((int)starts::arguments().size() == argc - 1 && (argc == 1 || starts::arguments()[0] == argv[1]), "it knows what it was started with");
    picking();
    own_window();
#ifndef _WIN32
    places();
#endif
    given_files();
    addresses();
    notices();
    calls();
    icons();
    closing();
    tray();
    written_keys();
    short_ways();
    hotkeys();
    picked_keys();
    started();
    return testing::finish();
}
