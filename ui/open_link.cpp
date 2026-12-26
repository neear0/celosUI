#include "ui.h"
#include "system/paths.h"

#ifdef _WIN32
#include <Windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <thread>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#else
#include "glfw/desktop.h"
#include <algorithm>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
extern char** environ;
#endif

// what other programs are for: links, files and where they are

using namespace celosia;

#ifdef _WIN32
template<class F> static void in_the_background(F f) { // it can take a while, and no frame waits for it
    std::thread([f = std::move(f)] {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        f();
        if (com)
            CoUninitialize();
    }).detach();
}

static bool start(const std::wstring& what) {
    in_the_background([what] { ShellExecuteW(nullptr, nullptr, what.c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
    return true;
}

static bool manager_shows(const std::filesystem::path& path) {
    in_the_background([path] {
        PIDLIST_ABSOLUTE const item = ILCreateFromPathW(path.c_str());
        const bool shown = item && SUCCEEDED(SHOpenFolderAndSelectItems(item, 0, nullptr, 0));
        if (item)
            ILFree(item);
        if (!shown)
            ShellExecuteW(nullptr, nullptr, path.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    return true;
}
#else
using namespace celosia_glfw::dbus;

static bool start(std::string what) {
    char program[] = "xdg-open";
    char* const with[] = { program, what.data(), nullptr };
    posix_spawnattr_t how;
    posix_spawnattr_init(&how);
    posix_spawnattr_setflags(&how, POSIX_SPAWN_SETPGROUP); // ctrl+c in the terminal the app runs in isn't for the browser
    pid_t child = 0;
    const bool started = posix_spawnp(&child, program, nullptr, &how, with, environ) == 0;
    posix_spawnattr_destroy(&how);
    if (started)
        std::thread([child] { waitpid(child, nullptr, 0); }).detach(); // it's done once the browser has it, or when that's closed
    return started;
}

// xdg-open only opens the folder. most file managers can be asked to show a file in it, over the user's d-bus
struct t_asked { uint32_t serial; std::string folder; };
static std::mutex& guard = *new std::mutex; // the desktop's connection may outlive this file's
static std::vector<t_asked>& asked = *new std::vector<t_asked>;

static void take(t_message& message) {
    std::vector<std::string> folders; // nobody could show what's in them
    {
        const std::lock_guard lock(guard);
        std::erase_if(asked, [&](const t_asked& one) {
            const bool gone = message.type == t_message::gone, over = gone || (message.answers == one.serial && (message.type == t_message::answer || message.type == t_message::error));
            if (over && message.type != t_message::answer)
                folders.push_back(one.folder);
            return over;
        });
    }
    for (const std::string& folder : folders)
        start(folder);
}

static bool manager_shows(const std::filesystem::path& path) {
    t_connection* const desktop = celosia_glfw::desktop::connection();
    if (!desktop)
        return start(utf8_of(path.parent_path()));
    celosia_glfw::desktop::hear(take);
    t_writer values;
    const t_writer::t_array all = values.begin_array(4);
    values.text(platform::address_of(utf8_of(path)));
    values.end_array(all);
    values.text(""); // where the user clicked, for programs that know it
    const std::lock_guard lock(guard);
    asked.push_back({ desktop->send(call_to("org.freedesktop.FileManager1", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", "ShowItems", "ass", values)), utf8_of(path.parent_path()) });
    return true;
}
#endif

// a link can come from anywhere, from a model or from somebody else. so only what a browser or a mail program opens gets through,
// written in a way that none of it means anything on the way there
static std::string to_open(std::string_view address) {
    const auto begins = [address](std::string_view with) {
        if (address.size() <= with.size())
            return false;
        for (size_t i = 0; i < with.size(); i++)
            if ((address[i] | 0x20) != with[i])
                return false;
        return true;
    };
    std::string out;
    if (!begins("http://") && !begins("https://") && !begins("mailto:"))
        return out;
    for (const char c : address) {
        const bool plain = (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z') || (c > ' ' && c < 0x7F && !strchr("\"'<>\\^`{|}", c));
        if (plain)
            out += c;
        else {
            char byte[4];
            snprintf(byte, sizeof(byte), "%%%02X", (unsigned char)c);
            out += byte;
        }
    }
    return out;
}

bool celosia::platform::open_link(std::string_view address) {
    const std::string link = to_open(address);
    if (link.empty())
        return false;
    opened_link = link;
    return !native_window() || start({ link.begin(), link.end() }); // all of it is ascii
}

static std::filesystem::path there(std::string_view path) { // all of it, so that none of it is taken for something else. empty when there's nothing
    std::error_code error;
    std::filesystem::path out = path.empty() ? std::filesystem::path() : std::filesystem::absolute(path_of(path), error).lexically_normal();
    return std::filesystem::exists(out, error) ? out.make_preferred() : std::filesystem::path();
}

bool celosia::platform::open_path(std::string_view path) {
    const std::filesystem::path file = there(path);
    if (file.empty())
        return false;
    opened_path = utf8_of(file);
    return !native_window() || start(file.native());
}

bool celosia::platform::show_in_folder(std::string_view path) {
    std::filesystem::path file = there(path);
    if (file.empty())
        return false;
    if (!file.has_filename() && file != file.root_path()) // "/a/folder/" is it in /a
        file = file.parent_path();
    shown_path = utf8_of(file);
    return !native_window() || manager_shows(file);
}
