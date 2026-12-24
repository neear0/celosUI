#include "signup.h"
#include <ui/ui.h>

using namespace celosia;

// what's typed is kept in variables::config, so every test starts with an empty form
void signup() {
    std::string& name = variables::config::strings["name"];
    std::string& password = variables::config::strings["password"];
    int& plan = variables::config::ints["plan"];
    float& seats = variables::config::floats["seats"];
    bool& terms = variables::config::bools["terms"];
    std::string& result = variables::temporary::strings["result"];
    static const char* const plans[] = { "Free", "Team", "Company" };

    window::begin("signup", t_vec2(0, 0), ui::size);
    render::background();
    render::groupbox::area(t_rect(t_vec2(0, 0), ui::size));
    render::groupbox::begin("Sign up", "", render::groupbox::e_group_layout::fullscreen);
    widgets::text_box("Name", &name, { .hint = "At least three letters" });
    widgets::text_box("Password", &password, { .password = true });
    widgets::combo("Plan", &plan, plans, count(plans));
    if (plan > 0)
        widgets::slider_float("Seats", &seats, 1.f, 50.f, "%.0f");
    widgets::checkbox("I agree to the terms", &terms);
    {
        const widgets::disabled until_filled(name.size() < 3 || password.empty() || !terms);
        if (widgets::button("Create account"))
            result = "Welcome, " + name;
    }
    if (!result.empty())
        widgets::text(result.c_str());
    render::groupbox::end();
    window::end();
}
