#include "folders.h"
#include "paths.h"
#include "../ui.h"
#include <algorithm>
#include <cstdlib>
#ifdef _WIN32
#include "../win32/ui_win32.h"
#include <shlobj.h>
#else
#include <fstream>
#include <sys/stat.h>
#endif

using namespace celosia;
namespace fs = std::filesystem;

static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c | 0x20) : c; }
static bool comes_before(std::string_view a, std::string_view b) { // "File 2" before "file 10"
    size_t i = 0, j = 0;
    const auto digit = [](std::string_view text, size_t at) { return at < text.size() && text[at] >= '0' && text[at] <= '9'; };
    const auto take_number = [&digit](std::string_view text, size_t& at) {
        while (text[at] == '0' && digit(text, at + 1))
            at++;
        const size_t begin = at;
        while (digit(text, at))
            at++;
        return text.substr(begin, at - begin);
    };
    while (i < a.size() && j < b.size())
        if (digit(a, i) && digit(b, j)) {
            const std::string_view one = take_number(a, i), other = take_number(b, j);
            if (one != other)
                return one.size() != other.size() ? one.size() < other.size() : one < other;
        }
        else if (const char x = low(a[i++]), y = low(b[j++]); x != y)
            return (unsigned char)x < (unsigned char)y;
    const size_t left_a = a.size() - i, left_b = b.size() - j;
    return left_a != left_b ? left_a < left_b : a < b;
}

static void read_entries(const std::string& path, t_folder& out);
t_folder celosia::read_folder(const std::string& path) {
    t_folder out;
    read_entries(path, out);
    std::sort(out.entries.begin(), out.entries.end(), [](const t_file_entry& a, const t_file_entry& b) { return a.folder != b.folder ? a.folder : comes_before(a.name, b.name); });
    return out;
}

static void add_users(std::vector<t_place>& places);
static void add_others(std::vector<t_place>& places, const char* computer_name);
static void add_place(std::vector<t_place>& places, const std::string& name, const fs::path& path, bool apart = false) { // when it's there and not in it already
    std::error_code error;
    const std::string text = tidy(path);
    if (!name.empty() && fs::is_directory(path, error) && std::none_of(places.begin(), places.end(), [&](const t_place& place) { return place.path == text; }))
        places.push_back({ name, text, apart });
}

std::vector<t_place> celosia::find_places(const char* home_name, const char* computer_name) {
    std::vector<t_place> out;
    add_place(out, home_name, path_of(home_folder()));
    add_users(out);
    add_others(out, computer_name);
    return out;
}

#ifdef _WIN32

static void read_entries(const std::string& path, t_folder& out) {
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileExW((path_of(path) / L"*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    out.readable = search != INVALID_HANDLE_VALUE || GetLastError() == ERROR_FILE_NOT_FOUND; // that's an empty drive
    if (search == INVALID_HANDLE_VALUE)
        return;
    const auto whole_one = [](DWORD high, DWORD low) { return (uint64_t)high << 32 | low; };
    do {
        std::string name = celosia_win32::narrow(found.cFileName);
        if (name == "." || name == "..")
            continue;
        const bool folder = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, hidden = (found.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0 || name.starts_with('.');
        const uint64_t changed = whole_one(found.ftLastWriteTime.dwHighDateTime, found.ftLastWriteTime.dwLowDateTime) / 10000000, unix_epoch = 11644473600; // it counts from 1601
        out.entries.push_back({ std::move(name), folder, hidden, whole_one(found.nFileSizeHigh, found.nFileSizeLow), (std::time_t)(larger(changed, unix_epoch) - unix_epoch) });
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

std::string celosia::home_folder() {
    const wchar_t* const path = _wgetenv(L"USERPROFILE");
    return path && *path ? celosia_win32::narrow(path) : "C:\\";
}

static void add_users(std::vector<t_place>& places) { // they can be elsewhere, and have another name for the user than on the disk
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    for (const KNOWNFOLDERID& id : { FOLDERID_Desktop, FOLDERID_Documents, FOLDERID_Downloads, FOLDERID_Music, FOLDERID_Pictures, FOLDERID_Videos }) {
        IShellItem* item = nullptr;
        if (FAILED(SHGetKnownFolderItem(id, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&item))))
            continue;
        wchar_t* name = nullptr, * path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
            add_place(places, celosia_win32::narrow(name), path);
        CoTaskMemFree(name);
        CoTaskMemFree(path);
        item->Release();
    }
    if (com)
        CoUninitialize();
}

static void add_others(std::vector<t_place>& places, const char*) {
    const size_t before = places.size();
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; i++)
        if (drives >> i & 1) {
            const std::string name = { (char)('A' + i), ':' };
            add_place(places, name, path_of(name + "\\"), places.size() == before);
        }
}

#else

static void read_entries(const std::string& path, t_folder& out) {
    std::error_code error;
    fs::directory_iterator it(path_of(path), error);
    out.readable = !error;
    for (; !error && it != fs::directory_iterator(); it.increment(error)) {
        struct stat info = {}; // of what a link goes to
        stat(it->path().c_str(), &info);
        std::string name = utf8_of(it->path().filename());
        const bool hidden = name.starts_with('.');
        out.entries.push_back({ std::move(name), S_ISDIR(info.st_mode), hidden, S_ISREG(info.st_mode) ? (uint64_t)info.st_size : 0, info.st_mtime });
    }
}

std::string celosia::home_folder() {
    const char* const path = getenv("HOME");
    return path && *path ? path : "/";
}

static fs::path settings() {
    const char* const path = getenv("XDG_CONFIG_HOME");
    return path && *path ? fs::path(path) : fs::path(home_folder()) / ".config";
}

static void add_users(std::vector<t_place>& places) {
    std::string line;
    for (std::ifstream file(settings() / "user-dirs.dirs"); std::getline(file, line); ) { // XDG_PICTURES_DIR="$HOME/Bilder"
        const size_t begin = line.find("=\""), end = line.rfind('"');
        if (!line.starts_with("XDG_") || begin == std::string::npos || end < begin + 2)
            continue;
        std::string path = line.substr(begin + 2, end - begin - 2);
        if (path.starts_with("$HOME"))
            path.replace(0, 5, home_folder());
        add_place(places, fs::path(path).filename().string(), path); // called what the user calls it
    }
}

static void add_others(std::vector<t_place>& places, const char* computer_name) {
    const size_t before = places.size();
    std::string line;
    for (std::ifstream file(settings() / "gtk-3.0/bookmarks"); std::getline(file, line); ) { // what's pinned in the file manager: file:///home/ada/a%20project Project
        const size_t space = line.find(' ');
        const std::string path = platform::file_at(line.substr(0, space));
        if (!path.empty())
            add_place(places, space != std::string::npos ? line.substr(space + 1) : fs::path(path).filename().string(), path, places.size() == before);
    }
    add_place(places, computer_name, "/", true);
    const char* const user = getenv("USER");
    for (const std::string& drives : { std::string("/run/media/") + (user ? user : ""), std::string("/media/") + (user ? user : ""), std::string("/mnt") }) {
        std::error_code error;
        for (fs::directory_iterator it(drives, error); !error && it != fs::directory_iterator(); it.increment(error))
            add_place(places, it->path().filename().string(), it->path());
    }
}

#endif
