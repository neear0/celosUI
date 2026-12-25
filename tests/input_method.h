#pragma once
#include "bus.h"
#include <X11/keysym.h>
#include <array>
#include <map>

// an input method for the window test, which speaks to apps like ibus does. letters are put together, and space types them as
// capital ones. enter does as well, but the app gets it too. the last letter is marked, as if something was picked for it

class t_input_method : public t_test_bus {
public:
    std::atomic<int> keys = 0; // it was asked about
    std::map<std::string, std::string> composed; // for each window
    std::string focused;       // the window that has the focus
    int at[4] = {};            // where text is typed on the screen, its size after that

    t_input_method() {
        setenv("XMODIFIERS", "@im=ibus", 1);
        setenv("IBUS_ADDRESS", address().c_str(), 1);
        start();
    }
    ~t_input_method() { stop(); }

private:
    void hear(int app, const t_message& message) override {
        t_reader in = { .bytes = message.body };
        t_writer values;
        const char* kind = "";
        if (message.member == "CreateInputContext") {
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
            values.number((uint32_t)(!(state & 1u << 2) && press(app, message.path, symbol, (state & 1u << 30) != 0))); // with ctrl it's no letter
            kind = "b";
        }
        answer(app, message, kind, values);
    }

    bool press(int app, const std::string& window, uint32_t symbol, bool up) { // true when it uses it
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

    void finish(int app, const std::string& window, std::string letters) {
        if (letters.empty())
            return;
        composed[window].clear();
        show(app, window, "");
        t_writer values;
        text(values, letters);
        signal(app, window, "CommitText", "v", values);
    }

    void show(int app, const std::string& window, const std::string& letters) {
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

    void signal(int app, const std::string& window, const char* member, const char* signature, const t_writer& values) {
        t_message out;
        out.type = t_message::signal;
        out.path = window;
        out.interface = "org.freedesktop.IBus.InputContext";
        out.member = member;
        out.signature = signature;
        out.body = values.bytes;
        tell(app, out);
    }

    int contexts = 0;
};
