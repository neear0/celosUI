#include "signup.h"
#include <ui/testing/testing.h>

using namespace celosia;
using testing::check;

// tests the window in signup.cpp, without opening one. every t_app starts from nothing

static void signs_up() {
    testing::t_app app(signup);
    check(app.disabled("Create account"), "there's no account without a name");
    app.fill("Name", "Grace");
    app.fill("Password", "hunter2");
    app.click("I agree to the terms");
    app.click("Create account");
    check(app.has("Welcome, Grace"), "a filled in form makes an account");
}

static void picks_a_plan() {
    testing::t_app app(signup);
    check(!app.has("Seats"), "the free plan has no seats");
    app.click("Plan");
    app.click("Team");
    app.set("Seats", 12);
    check(app.value("Plan") == "Team" && app.value("Seats") == "12", "a team picks how many it has");
}

static void works_with_the_keyboard() {
    testing::t_app app(signup);
    app.press(keys::tab);
    app.type("Ada");
    app.press(keys::tab);
    app.type("secret");
    app.press(keys::tab); // the plan
    app.press(keys::tab);
    app.press(keys::space);
    check(app.on("I agree to the terms"), "space checks a checkbox");
    app.press(keys::tab);
    app.press(keys::enter);
    check(app.has("Welcome, Ada"), "it works without a mouse");
}

int main(int argc, char** argv) {
    if (!testing::start({ 420.f, 360.f }))
        return 1;
    signs_up();
    picks_a_plan();
    works_with_the_keyboard();
    if (argc > 1) { // a folder for pictures: the first time they're saved, after that it has to look the same
        testing::t_app app(signup);
        app.same_as(std::string(argv[1]) + "/signup.png");
    }
    return testing::finish();
}
