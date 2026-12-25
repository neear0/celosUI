#include "ui.h"

#ifdef _WIN32
#include <Windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <thread>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#else
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
extern char** environ;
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
    if (!native_window())
        return true;
#ifdef _WIN32
    std::thread([wide = std::wstring(link.begin(), link.end())] { // it can take a while, and no frame waits for it. all of it is ascii
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (com)
            CoUninitialize();
    }).detach();
    return true;
#else
    char program[] = "xdg-open";
    char* const with[] = { program, opened_link.data(), nullptr };
    posix_spawnattr_t how;
    posix_spawnattr_init(&how);
    posix_spawnattr_setflags(&how, POSIX_SPAWN_SETPGROUP); // ctrl+c in the terminal the app runs in isn't for the browser
    pid_t child = 0;
    const bool started = posix_spawnp(&child, program, nullptr, &how, with, environ) == 0;
    posix_spawnattr_destroy(&how);
    if (started)
        std::thread([child] { waitpid(child, nullptr, 0); }).detach(); // it's done once the browser has it, or when that's closed
    return started;
#endif
}
