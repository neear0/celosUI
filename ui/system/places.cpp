#include "../ui.h"
#include "as_text.h"
#include "saved.h"

// windows::keep_places(). where the windows are is looked at after their frames, and once more when the app ends: one that's only moved draws none

using namespace celosia;

static constexpr const char* first_one = "(first)"; // it has no name
static constexpr size_t most = 300; // an app can give each document a window of its own name, and nobody would ever take those away

static std::string written(const windows::t_place& place) {
    std::string out = as_text::of(place.pos) + ' ' + as_text::of(place.size);
    return place.maximized ? out + " maximized" : out;
}

static bool read(std::string_view text, windows::t_place* place) {
    if (!as_text::read(text, &place->pos) || !as_text::read(text, &place->size))
        return false;
    place->maximized = as_text::take_word(text) == "maximized";
    return true;
}

static void keep(std::string_view name, const windows::t_place& place) {
    const std::string text = written(place);
    saved::set(saved::windows, name.empty() ? first_one : name, &text);
}

static void end() {
    windows::each(windows::note_place);
    saved::write_now();
}

void celosia::windows::keep_places() {
    std::vector<std::string> left;
    saved::each(saved::windows, [&left](const std::string& name, const std::string& text) {
        if (t_place place; places().size() < most && read(text, &place))
            places()[name == first_one ? "" : name] = place;
        else
            left.push_back(name);
    });
    for (const std::string& name : left)
        saved::set(saved::windows, name, nullptr);
    keep_place = keep;
    ui::after_frames([] {
        if (!core::trial)
            note_place();
        platform::at_end(end);
    });
}
