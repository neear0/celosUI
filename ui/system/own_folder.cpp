#include "../ui.h"
#include "folders.h"
#include "paths.h"
#include <system_error>
#ifdef _WIN32
#include "../win32/utf16.h"
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#endif

// where an app's own files are, on each system where its users look for them

using namespace celosia;
namespace fs = std::filesystem;

#ifdef _WIN32
static fs::path place_for(platform::e_folder what) {
    wchar_t* path = nullptr;
    const HRESULT found = SHGetKnownFolderPath(what == platform::for_settings ? FOLDERID_RoamingAppData : FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &path); // settings go along with a user who has more than one computer
    const fs::path out = SUCCEEDED(found) ? fs::path(path) : fs::temp_directory_path();
    CoTaskMemFree(path);
    return out;
}

std::string celosia::home_folder() {
    const wchar_t* const path = _wgetenv(L"USERPROFILE");
    return path && *path ? celosia_win32::narrow(path) : "C:\\";
}
#else
static fs::path place_for(platform::e_folder what) {
    static constexpr struct { const char* variable, * at_home; } places[] = { { "XDG_CONFIG_HOME", ".config" }, { "XDG_DATA_HOME", ".local/share" }, { "XDG_STATE_HOME", ".local/state" }, { "XDG_CACHE_HOME", ".cache" } };
    const char* const path = getenv(places[what].variable);
    return path && *path == '/' ? fs::path(path) : path_of(home_folder()) / places[what].at_home;
}

std::string celosia::home_folder() {
    const char* const path = getenv("HOME");
    return path && *path ? path : "/";
}
#endif

std::string celosia::platform::folder_for(e_folder what) {
    const bool own = portable_folder.empty();
#ifdef _WIN32
    const bool several = true; // of these have the same place
#else
    const bool several = !own;
#endif
    const fs::path out = own ? place_for(what) / path_of(id_of_app()) : own_program().parent_path() / path_of(portable_folder);
    return tidy(what == for_cache && several ? out / "cache" : out);
}

bool celosia::make_folder(const std::string& path) {
    std::error_code error;
    if (fs::create_directories(path_of(path), error))
        fs::permissions(path_of(path), fs::perms::owner_all, error);
    return fs::is_directory(path_of(path), error);
}

std::string celosia::platform::own_folder(e_folder what) {
    std::string out = folder_for(what);
    make_folder(out);
    return out;
}
