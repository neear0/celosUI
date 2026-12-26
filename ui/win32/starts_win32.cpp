#include "../ui.h"
#include "../system/starts.h"
#include "utf16.h"
#include <windows.h>
#include <shellapi.h>
#include <thread>

// the app that runs waits at a pipe that has its name, and the next one says there what it was started with. glfw's backend has this from
// here as well

using namespace celosia;

static constexpr DWORD largest = 1 << 24; // more than a program can be started with
static std::thread& waiting = *new std::thread; // it goes on when the app ends without platform::destroy()
static HANDLE over = nullptr;                   // the app ends

namespace {
    struct t_handle {
        const HANDLE at;
        explicit t_handle(HANDLE at) : at(at) {}
        t_handle(const t_handle&) = delete;
        ~t_handle() {
            if (at && at != INVALID_HANDLE_VALUE)
                CloseHandle(at);
        }
    };
    struct t_pipe : t_handle {
        using t_handle::t_handle;
        // all of it, false when it takes longer than so many milliseconds, the other one is gone or the app ends
        bool say(const void* bytes, DWORD size, DWORD patience) const { return all(size, patience, [&](DWORD from, OVERLAPPED* way) { return WriteFile(at, (const char*)bytes + from, size - from, nullptr, way); }); }
        bool hear(void* bytes, DWORD size, DWORD patience) const { return all(size, patience, [&](DWORD from, OVERLAPPED* way) { return ReadFile(at, (char*)bytes + from, size - from, nullptr, way); }); }
        bool finish(OVERLAPPED& way, DWORD patience, DWORD* moved) const {
            const HANDLE any[] = { way.hEvent, over };
            const bool came = WaitForMultipleObjects(over ? 2 : 1, any, FALSE, patience) == WAIT_OBJECT_0;
            if (!came)
                CancelIoEx(at, &way);
            return GetOverlappedResult(at, &way, moved, TRUE) && came;
        }
    private:
        template<class F> bool all(DWORD size, DWORD patience, const F& some) const {
            const t_handle came(CreateEventW(nullptr, TRUE, FALSE, nullptr));
            for (DWORD done = 0, now = 0; done < size; done += now) {
                OVERLAPPED way = {};
                way.hEvent = came.at;
                if ((!some(done, &way) && GetLastError() != ERROR_IO_PENDING) || !finish(way, patience, &now) || now == 0)
                    return false;
            }
            return true;
        }
    };
}

static void hear_from(const t_pipe& other) {
    constexpr DWORD patience = 2000;
    DWORD size = 0;
    if (!other.hear(&size, sizeof(size), patience) || size > largest)
        return;
    std::string what(size, '\0');
    if (!other.hear(what.data(), size, patience) || !other.say("", 1, patience))
        return;
    starts::heard(std::move(what));
    char nothing;
    other.hear(&nothing, 1, patience); // what wasn't read yet is gone along with the connection, so that's for the other one to end
}

static void wait_for_others(HANDLE at) {
    const t_pipe pipe(at);
    const t_handle came(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    while (WaitForSingleObject(over, 0) == WAIT_TIMEOUT) {
        OVERLAPPED way = {};
        way.hEvent = came.at;
        DWORD none;
        const bool there = ConnectNamedPipe(at, &way) || GetLastError() == ERROR_PIPE_CONNECTED;
        if (there || (GetLastError() == ERROR_IO_PENDING && pipe.finish(way, INFINITE, &none)))
            hear_from(pipe);
        DisconnectNamedPipe(at);
    }
}

static void stop() {
    if (over)
        SetEvent(over);
    if (waiting.joinable())
        waiting.join();
    if (over)
        CloseHandle(over);
    over = nullptr;
}

bool celosia::starts::tell(const std::string& name, const std::function<std::string()>& what) {
    constexpr DWORD patience = 5000;
    DWORD session = 0; // one in each, the window of the other can't be seen in this one
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    const std::wstring address = L"\\\\.\\pipe\\" + celosia_win32::wide(name) + L' ' + std::to_wstring(session);
    for (int i = 0; i < 3; i++) { // the other one may end right now, or begin
        const HANDLE own = CreateNamedPipeW(address.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 16, 1 << 16, 0, nullptr);
        if (own != INVALID_HANDLE_VALUE) {
            stop(); // of another name that it had
            over = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            waiting = std::thread(wait_for_others, own);
            platform::at_end(stop);
            return false;
        }
        const t_pipe other(CreateFileW(address.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
        if (other.at == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_PIPE_BUSY) // it's talking to another one
                WaitNamedPipeW(address.c_str(), patience);
            continue;
        }
        ULONG program = 0;
        if (GetNamedPipeServerProcessId(other.at, &program))
            AllowSetForegroundWindow(program); // the user started this one, so it could come to the front
        const std::string all = what();
        const DWORD size = (DWORD)all.size();
        char answer;
        return other.say(&size, sizeof(size), patience) && other.say(all.data(), size, patience) && other.hear(&answer, 1, patience); // one that hangs doesn't keep the user from having another
    }
    return false;
}

std::vector<std::string> celosia::starts::arguments() {
    int count = 0;
    wchar_t** const all = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> out;
    for (int i = 1; i < count; i++)
        out.push_back(celosia_win32::narrow(all[i]));
    LocalFree(all);
    return out;
}

std::string celosia::starts::from_the_user() { return ""; } // AllowSetForegroundWindow() is what windows has for it
void celosia::starts::to_front(const std::string&) {}
