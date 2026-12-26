#include "../ui.h"
#include "paths.h"
#include "starts.h"
#include <utility>

// the user starts the app, for the first time or while it runs already. the second one only says what it was started with then, and ends

using namespace celosia;

static std::vector<std::string> with; // what the app hasn't asked for yet
static bool again = false;
static bool begun = false;            // what this one was started with was put in there

static std::string whole(const std::string& argument) { // the one that runs can be in another folder
    const std::string file = platform::file_at(argument);
    const std::filesystem::path path = path_of(file.empty() ? argument : file);
    std::error_code error;
    if (path.empty() || !std::filesystem::exists(path, error))
        return argument;
    const std::filesystem::path out = std::filesystem::absolute(path, error);
    return error ? argument : tidy(out);
}

static std::vector<std::string> own() {
    std::vector<std::string> out = starts::arguments();
    for (std::string& argument : out)
        argument = whole(argument);
    return out;
}

bool celosia::platform::runs_already() {
    return starts::tell(id_of_app(), [] {
        std::string what = starts::from_the_user() + '\0'; // none of them has a zero in it
        for (const std::string& argument : own())
            what += argument + '\0';
        return what;
    });
}

void celosia::starts::heard(std::string what) {
    ui::call([what = std::move(what)] {
        std::vector<std::string> texts;
        for (size_t at = 0, end; (end = what.find('\0', at)) != std::string::npos; at = end + 1)
            texts.push_back(what.substr(at, end - at));
        if (texts.empty())
            return;
        platform::start_again({ texts.begin() + 1, texts.end() });
        to_front(texts[0]);
        platform::show();
    });
}

void celosia::platform::start_again(const std::vector<std::string>& arguments) {
    with.insert(with.end(), arguments.begin(), arguments.end());
    again = true;
}

std::vector<std::string> celosia::platform::started_with() {
    if (core::trial)
        return {};
    if (!std::exchange(begun, true) && takes_arguments) {
        const std::vector<std::string> first = own();
        with.insert(with.begin(), first.begin(), first.end());
    }
    if (!with.empty())
        ui::animate(); // like for a click, what comes of it may only show in the next frame
    return std::exchange(with, {});
}

bool celosia::platform::started_again() {
    if (core::trial || !again)
        return false;
    ui::animate();
    return std::exchange(again, false);
}

static const ui::t_kept kept(ui::of_app, with, again, begun);
