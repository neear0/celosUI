#pragma once
#include "../ui/glfw/dbus.h"
#include <cstdlib>
#include <map>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

// an input method for the window test, which speaks to apps like ibus does. letters are put together, and space types them as
// capital ones. enter does as well, but the app gets it too. the last letter is marked, as if something was picked for it

class t_input_method {
public:
    std::atomic<bool> hangs = false;
    std::atomic<int> keys = 0; // it was asked about
    std::mutex mutex;          // of what's here
    std::map<std::string, std::string> composed; // for each window
    std::string focused;       // the window that has the focus
    int at[4] = {};            // where text is typed on the screen, its size after that

    t_input_method() {
        char folder[] = "/tmp/celosui_XXXXXX";
        path = std::string(mkdtemp(folder)) + "/bus";
        setenv("XMODIFIERS", "@im=ibus", 1);
        setenv("IBUS_ADDRESS", ("unix:path=" + path).c_str(), 1);
        start();
    }
    ~t_input_method() {
        stop();
        rmdir(path.substr(0, path.rfind('/')).c_str());
    }
    void start() {
        sockaddr_un to = {};
        to.sun_family = AF_UNIX;
        path.copy(to.sun_path, sizeof(to.sun_path) - 1);
        listening = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (bind(listening, (const sockaddr*)&to, sizeof(to)) || listen(listening, 8))
            printf("the input method can't be reached\n");
        ends = false;
        thread = std::thread([this] { serve(); });
    }
    void stop() {
        ends = true;
        thread.join();
        close(listening);
        unlink(path.c_str());
    }

private:
    using t_message = celosia_glfw::dbus::t_message;
    using t_writer = celosia_glfw::dbus::t_writer;
    using t_reader = celosia_glfw::dbus::t_reader;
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
                if (all[i + 1].revents && !hear(apps[i])) {
                    close(apps[i].socket);
                    apps.erase(apps.begin() + (ptrdiff_t)i);
                }
            if (all[0].revents)
                apps.push_back({ accept(listening, nullptr, nullptr), {} });
        }
        for (const t_app& app : apps)
            close(app.socket);
    }

    bool hear(t_app& app) {
        char bytes[4096];
        const ssize_t got = recv(app.socket, bytes, sizeof(bytes), 0);
        if (got <= 0)
            return false;
        app.in.append(bytes, (size_t)got);
        for (size_t end; !app.greeted && (end = app.in.find("\r\n")) != std::string::npos; app.in.erase(0, end + 2)) {
            app.greeted = app.in.starts_with("BEGIN");
            if (!app.greeted)
                send(app, "OK 0123456789abcdef0123456789abcdef\r\n");
        }
        t_message message;
        for (size_t length; app.greeted && (length = celosia_glfw::dbus::unpack(app.in, message)) != 0; app.in.erase(0, length)) {
            if (length == std::string::npos)
                return false;
            const std::lock_guard lock(mutex);
            answer(app, message);
        }
        return true;
    }

    void answer(t_app& app, const t_message& message) {
        t_reader in = { .bytes = message.body };
        t_writer values;
        std::string kind;
        if (message.member == "Hello") {
            values.text(":1.1");
            kind = "s";
        }
        else if (message.member == "CreateInputContext") {
            const std::string name = "/org/freedesktop/IBus/InputContext_" + std::to_string(++contexts);
            composed[name];
            values.text(name);
            kind = "o";
        }
        else if (message.member == "FocusIn")
            focused = message.path;
        else if (message.member == "FocusOut" || message.member == "Reset") { // it types it all the same, like ibus does with korean
            finish(app, message.path, composed[message.path]);
            if (message.member == "FocusOut" && focused == message.path)
                focused.clear();
        }
        else if (message.member == "Destroy")
            composed.erase(message.path);
        else if (message.member == "SetCursorLocation")
            for (int& value : at)
                value = in.number<int32_t>();
        else if (message.member == "ProcessKeyEvent") {
            const uint32_t symbol = in.number<uint32_t>();
            in.number<uint32_t>();
            const uint32_t state = in.number<uint32_t>();
            values.number((uint32_t)press(app, message.path, symbol, (state & 1u << 30) != 0));
            kind = "b";
        }
        if (!message.wants_answer)
            return;
        t_message out;
        out.type = t_message::answer;
        out.answers = message.serial;
        out.signature = kind;
        out.body = values.bytes;
        tell(app, out);
    }

    bool press(t_app& app, const std::string& window, uint32_t symbol, bool up) { // true when it uses it
        std::string& letters = composed[window];
        if (up)
            return false;
        keys++;
        if (symbol >= 'a' && symbol <= 'z')
            show(app, window, letters += (char)symbol);
        else if (letters.empty())
            return false;
        else if (symbol == XK_BackSpace) {
            letters.pop_back();
            show(app, window, letters);
        }
        else {
            std::string capital;
            for (const char c : letters)
                capital += (char)(c - 'a' + 'A');
            finish(app, window, capital);
            return symbol == ' ';
        }
        return true;
    }

    void finish(t_app& app, const std::string& window, std::string letters) {
        if (letters.empty())
            return;
        composed[window].clear();
        show(app, window, "");
        t_writer values;
        text(values, letters);
        signal(app, window, "CommitText", "v", values);
    }

    void show(t_app& app, const std::string& window, const std::string& letters) {
        t_writer values;
        text(values, letters);
        values.number((uint32_t)letters.size());
        values.number((uint32_t)!letters.empty());
        signal(app, window, "UpdatePreeditText", "vub", values);
    }

    static void begin(t_writer& values, const char* kind, const char* name) {
        values.signature(kind);
        values.align(8);
        values.text(name);
        values.end_array(values.begin_array(8));
    }
    static void text(t_writer& values, const std::string& letters) {
        begin(values, "(sa{sv}sv)", "IBusText");
        values.text(letters);
        begin(values, "(sa{sv}av)", "IBusAttrList");
        const t_writer::t_array looks = values.begin_array(1);
        const uint32_t size = (uint32_t)letters.size();
        for (const std::array<uint32_t, 4>& look : { std::array<uint32_t, 4>{ 1, 1, 0, size }, { 3, 0xFFFFFF, size - 1, size } }) { // a line under it, and a background
            begin(values, "(sa{sv}uuuu)", "IBusAttribute");
            for (const uint32_t value : look)
                values.number(value);
        }
        values.end_array(looks);
    }

    void signal(t_app& app, const std::string& window, const char* member, const char* signature, const t_writer& values) {
        t_message out;
        out.type = t_message::signal;
        out.path = window;
        out.interface = "org.freedesktop.IBus.InputContext";
        out.member = member;
        out.signature = signature;
        out.body = values.bytes;
        tell(app, out);
    }
    void tell(t_app& app, t_message& message) {
        message.serial = ++serial;
        send(app, celosia_glfw::dbus::pack(message));
    }
    static void send(t_app& app, const std::string& bytes) { (void)!::send(app.socket, bytes.data(), bytes.size(), MSG_NOSIGNAL); }

    std::string path;
    std::thread thread;
    std::atomic<bool> ends = false;
    int listening = -1, contexts = 0;
    uint32_t serial = 0;
};
