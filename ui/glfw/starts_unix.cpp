#ifndef _WIN32
#include "ui_glfw.h"
#include "../system/starts.h"
#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>

// the app that runs waits at a socket that has its name, and the next one says there what it was started with. such a name isn't a file, so
// it's gone along with the app however that ended

using namespace celosia;

static constexpr uint32_t largest = 1 << 24; // more than a program can be started with
static std::thread& waiting = *new std::thread; // it goes on when the app ends without platform::destroy()
static int over = -1; // a pipe, it's closed when the app ends

namespace {
    struct t_socket {
        const int at;
        explicit t_socket(int at) : at(at) {}
        t_socket(const t_socket&) = delete;
        ~t_socket() {
            if (at != -1)
                close(at);
        }
        void patience(int seconds) const { // for the other one
            const timeval time = { seconds, 0 };
            setsockopt(at, SOL_SOCKET, SO_RCVTIMEO, &time, sizeof(time));
            setsockopt(at, SOL_SOCKET, SO_SNDTIMEO, &time, sizeof(time));
        }
        bool is_user() const { // names like that aren't guarded, another user of the computer could take it
            ucred other = {};
            socklen_t size = sizeof(other);
            return getsockopt(at, SOL_SOCKET, SO_PEERCRED, &other, &size) == 0 && other.uid == getuid();
        }
        bool say(const void* bytes, size_t size) const { return all(size, [&](size_t from) { return send(at, (const char*)bytes + from, size - from, MSG_NOSIGNAL); }); }
        bool hear(void* bytes, size_t size) const { return all(size, [&](size_t from) { return recv(at, (char*)bytes + from, size - from, 0); }); }
    private:
        template<class F> static bool all(size_t size, const F& some) {
            for (size_t done = 0; done < size;) {
                const ssize_t now = some(done);
                if (now > 0)
                    done += (size_t)now;
                else if (now == 0 || errno != EINTR)
                    return false;
            }
            return true;
        }
    };
}

static sockaddr_un address_of(const std::string& name, socklen_t* size) {
    const char* const at = getenv("DISPLAY"); // one on each of them, the window of the other can't be seen on this one
    std::string display = at ? at : "";
    if (const size_t screen = display.find('.', display.rfind(':')); screen != std::string::npos) // ":0.0"
        display.resize(screen);
    std::string all = name + ' ' + std::to_string(getuid()) + ' ' + display;
    sockaddr_un out = {};
    out.sun_family = AF_UNIX;
    constexpr size_t room = sizeof(out.sun_path) - 1; // a zero in front makes it a name in place of a file
    if (all.size() > room)
        all = all.substr(0, room - 20) + ' ' + std::to_string(hash(all));
    all.copy(out.sun_path + 1, room);
    *size = (socklen_t)(offsetof(sockaddr_un, sun_path) + 1 + all.size());
    return out;
}

static void hear_from(const t_socket& other) {
    other.patience(2);
    uint32_t size = 0;
    if (!other.is_user() || !other.hear(&size, sizeof(size)) || size > largest)
        return;
    std::string what(size, '\0');
    if (other.hear(what.data(), size) && other.say("", 1))
        starts::heard(std::move(what));
}

static void wait_for_others(int at, int end) {
    const t_socket own(at), its_end(end);
    for (;;) {
        pollfd any[] = { { at, POLLIN, 0 }, { end, POLLIN, 0 } };
        if ((poll(any, 2, -1) < 0 && errno != EINTR) || any[1].revents)
            return;
        if (!any[0].revents)
            continue;
        const t_socket other(accept4(at, nullptr, nullptr, SOCK_CLOEXEC));
        if (other.at != -1)
            hear_from(other);
        else if (errno != EINTR && errno != ECONNABORTED)
            usleep(100000); // there are too many open files, or something like that
    }
}

static void stop() {
    if (over != -1)
        close(over);
    over = -1;
    if (waiting.joinable())
        waiting.join();
}

bool celosia::starts::tell(const std::string& name, const std::function<std::string()>& what) {
    socklen_t size;
    const sockaddr_un address = address_of(name, &size);
    for (int i = 0; i < 3; i++) { // the other one may end right now, or begin
        const int at = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (at == -1)
            return false;
        int ends[2];
        if (bind(at, (const sockaddr*)&address, size) == 0 && listen(at, 16) == 0 && pipe2(ends, O_CLOEXEC) == 0) {
            stop(); // of another name that it had
            over = ends[1];
            waiting = std::thread(wait_for_others, at, ends[0]);
            platform::at_end(stop);
            return false;
        }
        close(at);
        const t_socket other(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
        other.patience(5);
        if (connect(other.at, (const sockaddr*)&address, size) != 0)
            continue;
        const std::string all = what();
        const uint32_t length = (uint32_t)all.size();
        char answer;
        return other.is_user() && other.say(&length, sizeof(length)) && other.say(all.data(), length) && other.hear(&answer, 1); // one that hangs doesn't keep the user from having another
    }
    return false;
}

std::vector<std::string> celosia::starts::arguments() {
    std::ifstream file("/proc/self/cmdline", std::ios::binary);
    const std::string all{ std::istreambuf_iterator<char>(file), {} };
    std::vector<std::string> out;
    for (size_t at = 0, end; (end = all.find('\0', at)) != std::string::npos; at = end + 1)
        out.push_back(all.substr(at, end - at));
    if (!out.empty())
        out.erase(out.begin());
    return out;
}

static unsigned long time_now() { // the x server's, 0 without one
    Display* const display = XOpenDisplay(nullptr);
    if (!display)
        return 0;
    const Window window = XCreateWindow(display, DefaultRootWindow(display), 0, 0, 1, 1, 0, 0, InputOnly, CopyFromParent, 0, nullptr);
    XSelectInput(display, window, PropertyChangeMask);
    XChangeProperty(display, window, XA_WM_NAME, XA_STRING, 8, PropModeAppend, nullptr, 0);
    XEvent event;
    XWindowEvent(display, window, PropertyChangeMask, &event);
    XCloseDisplay(display);
    return event.xproperty.time;
}

std::string celosia::starts::from_the_user() {
    const unsigned long now = time_now();
    for (const char* const name : { "DESKTOP_STARTUP_ID", "XDG_ACTIVATION_TOKEN" }) {
        const char* const token = getenv(name);
        const char* const time = token ? strstr(token, "_TIME") : nullptr;
        if (token && *token && (!time || (uint32_t)(now - strtoul(time + 5, nullptr, 10)) < 60000)) // some terminals leave theirs to what's started in them
            return token;
    }
    return "_TIME" + std::to_string(now); // by hand, which was just now
}

void celosia::starts::to_front(const std::string& from_the_user) { celosia_glfw::x11::user_asked(from_the_user); }
#endif
