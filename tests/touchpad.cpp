#include "../ui/ui.h"
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <chrono>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

// a real window that's scrolled with a touchpad. xorg has a driver for tests, whose devices do what they're told over a socket, and
// touchpad.sh starts a server with one of them. how far something scrolls with what comes in is in scrolling.cpp

using namespace celosia;

static int broken = 0;

static void report(bool ok, const std::string& what) {
    printf("%-8s %s\n", ok ? "ok" : "BROKEN", what.c_str());
    fflush(stdout);
    broken += !ok;
}

class t_touchpad { // the messages are the ones in xserver's xf86-input-inputtest-protocol.h
public:
    explicit t_touchpad(const char* path) {
        sockaddr_un to = {};
        to.sun_family = AF_UNIX;
        strncpy(to.sun_path, path, sizeof(to.sun_path) - 1);
        struct { t_message head; uint16_t major = 1, minor = 0; } hello;
        hello.head = { sizeof(hello), 0 };
        struct { t_message head; uint16_t major, minor; } answer;
        there = connect(connection, (sockaddr*)&to, sizeof(to)) == 0 && send(hello) && read(connection, &answer, sizeof(answer)) == sizeof(answer);
    }
    ~t_touchpad() { close(connection); }
    void scroll(float down, float right = 0.f) { // 120 is a notch of a wheel, and 15 pixels of the fingers
        t_motion motion;
        if (down != 0.f)
            motion.set(3, down);
        if (right != 0.f)
            motion.set(2, right);
        do_it(motion);
    }
    void move(float right, float down) { // the mouse
        t_motion motion;
        motion.set(0, right), motion.set(1, down);
        do_it(motion);
    }
    void lift() {
        t_motion motion;
        motion.set(3, 0.f);
        do_it(motion);
    }
    void click(int button) {
        for (const bool down : { true, false }) {
            t_button click;
            click.button = button;
            click.down = down;
            do_it(click);
        }
    }
    bool there = false;

private:
    struct t_message { uint32_t length = 0, type = 0; };
    struct t_values {
        uint32_t has_unaccelerated = 0;
        uint8_t mask[8] = {};
        double values[64] = {}, unaccelerated[64] = {};
    };
    struct t_motion {
        t_message head = { sizeof(t_motion), 2 };
        uint32_t absolute = 0;
        t_values values;
        void set(int axis, double value) { values.mask[axis / 8] |= 1 << axis % 8, values.values[axis] = value; }
    };
    struct t_button {
        t_message head = { sizeof(t_button), 4 };
        int32_t absolute = 0, button = 0;
        uint32_t down = 0;
        t_values values;
    };
    template<class T> bool send(const T& message) { return write(connection, &message, sizeof(message)) == sizeof(message); }
    template<class T> void do_it(const T& message) { // and waits until the server has
        const t_message wait = { sizeof(wait), 1 };
        t_message done;
        there = there && send(message) && send(wait) && read(connection, &done, sizeof(done)) == sizeof(done);
    }
    const int connection = socket(AF_UNIX, SOCK_STREAM, 0);
};

struct t_came { // in to a window, since it was looked at last
    float down = 0.f, right = 0.f;
    bool exact = false, eased = false, by_itself = false;
    int frames = 0;
};
static t_came first, second;

static void take(t_came& came) {
    came.frames++;
    came.down -= input::wheel();
    came.right -= input::wheel_to_side();
    if (input::wheel() != 0.f || input::wheel_to_side() != 0.f)
        (input::wheel_goes_on() ? came.by_itself : input::wheel_is_exact() ? came.exact : came.eased) = true;
}
static void draw() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    take(first);
    window::end();
}
static void draw_second() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    take(second);
    window::end();
}

static bool run(float seconds, const std::function<bool()>& until = [] { return false; }) {
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count() < seconds) {
        platform::poll();
        ui::render(draw);
        if (until())
            return true;
    }
    return false;
}
static t_came came(t_came& of) { // all that did, once nothing more does
    run(0.2f);
    float before = 0.f;
    run(3.f, [&] { return of.down + of.right == std::exchange(before, of.down + of.right) && ui::idle(); });
    return std::exchange(of, {});
}
static bool about(float a, float b) { return fabsf(a - b) < 0.0002f; }
static std::string amount(const t_came& of) { return std::to_string(of.down) + " notches down and " + std::to_string(of.right) + " to the right in " + std::to_string(of.frames) + " frames"; }

int main(int argc, char** argv) {
    t_touchpad pad(argc > 1 ? argv[1] : "");
    Display* const display = XOpenDisplay(nullptr);
    if (!pad.there || !display) {
        printf("there's no touchpad to move, skipped\n");
        return 77;
    }
    const auto point = [&](float x, float y) {
        XWarpPointer(display, None, DefaultRootWindow(display), 0, 0, 0, 0, (int)x, (int)y);
        XFlush(display);
        run(0.2f);
        first = second = {};
    };
    const Atom tapping = XInternAtom(display, "libinput Tapping Enabled", False);
    int id = 0, count = 0;
    XIDeviceInfo* const devices = XIQueryDevice(display, XIAllDevices, &count);
    for (int i = 0; i < count; i++)
        if (!strcmp(devices[i].name, "touchpad"))
            id = devices[i].deviceid;
    XIFreeDeviceInfo(devices);
    const auto becomes_touchpad = [&](bool is) { // its driver has that when it's one
        const unsigned char on = 1;
        if (is)
            XIChangeProperty(display, id, tapping, XA_INTEGER, 8, PropModeReplace, (unsigned char*)&on, 1);
        else
            XIDeleteProperty(display, id, tapping);
        XSync(display, False);
        point(5.f, 5.f); // it's asked for once the mouse comes back
        point(300.f, 300.f);
    };

    if (!platform::create("CelosUI touchpad checks", t_vec2(100.f, 100.f), t_vec2(500.f, 400.f)))
        return 1;
    initialize::fonts();
    run(0.5f);
    becomes_touchpad(true);

    pad.scroll(40.f);
    t_came now = came(first);
    report(about(now.down, 0.1f) && now.right == 0.f && now.exact && !now.eased, "less than what would be a click of the wheel is there right away: " + amount(now));
    for (int i = 0; i < 60; i++) {
        pad.scroll(8.f);
        run(0.004f);
    }
    now = came(first);
    report(about(now.down, 1.2f) && !now.eased && !now.by_itself, "in many steps it's as far, the clicks that come with it don't count: " + amount(now));
    for (int i = 0; i < 60; i++) { // faster than the window looks
        pad.scroll(-8.f);
        usleep(1000);
    }
    now = came(first);
    report(about(now.down, -1.2f) && !now.eased, "also while nobody looks: " + amount(now));
    pad.scroll(0.f, 40.f);
    now = came(first);
    report(now.down == 0.f && about(now.right, 0.1f) && now.exact, "to the side: " + amount(now));

    const auto push = [&](int then) { // milliseconds
        for (int i = 0; i < 20; i++) {
            pad.scroll(20.f);
            run(0.008f);
        }
        usleep(then * 1000);
        pad.lift();
        return came(first);
    };
    now = push(0);
    report(now.down > 1.5f && now.down < 5.f && now.by_itself, "lifted while the fingers go it goes on: " + amount(now));
    now = push(100);
    report(about(now.down, 1.f) && !now.by_itself, "once they rested it stays: " + amount(now));

    if (std::system("xdotool click 5"))
        printf("xdotool didn't work\n");
    now = came(first);
    report(now.down == 1.f && now.eased && !now.exact, "a wheel that only clicks: " + amount(now));
    pad.click(4);
    now = came(first);
    report(now.down != 0.f && now.eased != now.exact, "and one that's told about both ways counts once: " + amount(now));

    windows::open("Second", t_vec2(300.f, 200.f), draw_second);
    run(0.5f);
    {
        const ui::meanwhile in(windows::state("Second"));
        platform::set_window_rect(t_rect(700.f, 100.f, 1000.f, 300.f));
    }
    run(0.3f);
    point(850.f, 200.f);
    pad.scroll(40.f);
    now = came(second);
    report(about(now.down, 0.1f) && first.down == 0.f, "another window that the mouse is over scrolls: " + amount(now));
    first = {};
    const auto meanwhile = [&](const std::function<void()>& f) { // 60 times in 0.6 seconds, while the windows go on
        std::thread often([&] {
            for (int i = 0; i < 60; i++) {
                f();
                usleep(10000);
            }
        });
        run(0.6f);
        often.join();
    };
    meanwhile([&] { pad.move(1.f, 0.f), pad.move(-1.f, 0.f); });
    report(first.frames < 12 && second.frames > 20, "the mouse moves in there and the first one rests: " + amount(first) + ", " + std::to_string(second.frames) + " in the other");
    windows::close("Second");
    run(0.5f);
    first = {};
    meanwhile([&] { pad.scroll(8.f); });
    report(first.down == 0.f && first.frames < 12, "where it was nothing does anymore, and there's no frame for that: " + amount(first)); // one after each tenth of a second is
    point(300.f, 300.f);
    pad.scroll(40.f);
    now = came(first);
    report(about(now.down, 0.1f), "back in the first one it does: " + amount(now));

    becomes_touchpad(false);
    pad.scroll(120.f);
    now = came(first);
    report(now.down == 1.f && now.eased && !now.exact, "a mouse's wheel turns by whole notches: " + amount(now));
    for (int i = 0; i < 8; i++) {
        pad.scroll(-15.f);
        run(0.01f);
    }
    now = came(first);
    report(now.down == -1.f && now.eased && !now.exact, "a fine one by parts of them, which are eased too: " + amount(now));
    pad.lift();
    now = came(first);
    report(now.down == 0.f, "and doesn't go on by itself: " + amount(now));
    for (int i = 0; i < 10; i++) { // as in a wayland session, where there's only one device for all of them
        pad.scroll(i == 5 ? 24.f : 23.3f);
        run(0.01f);
    }
    pad.lift();
    now = came(first);
    report(now.down > (9 * 23.3f + 24.f) / 120.f * 0.3f && now.exact && now.by_itself && !now.eased, "uneven numbers are the fingers', also of one that isn't known as a touchpad: " + amount(now));

    printf("%d broken\n", broken);
    platform::destroy();
    return broken != 0;
}
