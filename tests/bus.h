#pragma once
#include "../ui/glfw/dbus.h"
#include <cstdlib>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

// a d-bus of the window test's own, with somebody on it who apps talk to: an input method or a screen reader

class t_test_bus {
public:
    std::atomic<bool> hangs = false;
    std::mutex mutex; // of what's known about the apps

    t_test_bus() {
        char folder[] = "/tmp/celosui_XXXXXX";
        path = std::string(mkdtemp(folder)) + "/bus";
    }
    ~t_test_bus() { rmdir(path.substr(0, path.rfind('/')).c_str()); }
    std::string address() const { return "unix:path=" + path; }
    void start() {
        sockaddr_un to = {};
        to.sun_family = AF_UNIX;
        path.copy(to.sun_path, sizeof(to.sun_path) - 1);
        listening = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (bind(listening, (const sockaddr*)&to, sizeof(to)) || listen(listening, 8))
            printf("nobody can reach %s\n", path.c_str());
        ends = false;
        thread = std::thread([this] { serve(); });
    }
    void stop() {
        if (!thread.joinable())
            return;
        ends = true;
        thread.join();
        close(listening);
        unlink(path.c_str());
    }

protected:
    using t_message = celosia_glfw::dbus::t_message;
    using t_writer = celosia_glfw::dbus::t_writer;
    using t_reader = celosia_glfw::dbus::t_reader;

    // on the bus' thread, with the mutex. socket is one of an app's connections
    virtual void hear(int socket, const t_message& message) = 0;
    virtual void gone(int) {}

    uint32_t tell(int socket, t_message message) { // its serial
        message.serial = ++serial;
        send(socket, celosia_glfw::dbus::pack(message));
        return serial;
    }
    void answer(int socket, const t_message& call, const char* signature, const t_writer& values) {
        if (!call.wants_answer)
            return;
        t_message out = answer_to(call);
        out.signature = signature;
        out.body = values.bytes;
        tell(socket, out);
    }
    static void send(int socket, const std::string& bytes) { (void)!::send(socket, bytes.data(), bytes.size(), MSG_NOSIGNAL); }

private:
    struct t_app { int socket; std::string in; bool greeted = false; };

    void serve() {
        std::vector<t_app> apps;
        while (!ends) {
            std::vector<pollfd> all = { { listening, POLLIN, 0 } };
            for (const t_app& app : apps)
                all.push_back({ app.socket, POLLIN, 0 });
            if (poll(all.data(), all.size(), 20) <= 0 || hangs)
                continue;
            for (size_t i = apps.size(); i-- > 0; )
                if (all[i + 1].revents && !receive(apps[i])) {
                    leave(apps[i]);
                    apps.erase(apps.begin() + (ptrdiff_t)i);
                }
            if (all[0].revents)
                apps.push_back({ accept(listening, nullptr, nullptr), {} });
        }
        for (const t_app& app : apps)
            leave(app);
    }

    void leave(const t_app& app) {
        const std::lock_guard lock(mutex);
        gone(app.socket);
        close(app.socket);
    }

    bool receive(t_app& app) {
        char bytes[4096];
        const ssize_t got = recv(app.socket, bytes, sizeof(bytes), 0);
        if (got <= 0)
            return false;
        app.in.append(bytes, (size_t)got);
        for (size_t end; !app.greeted && (end = app.in.find("\r\n")) != std::string::npos; app.in.erase(0, end + 2)) {
            app.greeted = app.in.starts_with("BEGIN");
            if (!app.greeted)
                send(app.socket, "OK 0123456789abcdef0123456789abcdef\r\n");
        }
        t_message message;
        for (size_t length; app.greeted && (length = celosia_glfw::dbus::unpack(app.in, message)) != 0; app.in.erase(0, length)) {
            if (length == std::string::npos)
                return false;
            const std::lock_guard lock(mutex);
            if (message.member != "Hello") {
                hear(app.socket, message);
                continue;
            }
            t_writer name;
            name.text(":1." + std::to_string(app.socket));
            answer(app.socket, message, "s", name);
        }
        return true;
    }

    std::string path;
    std::thread thread;
    std::atomic<bool> ends = false;
    int listening = -1;
    uint32_t serial = 0;
};
