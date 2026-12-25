#include "pages.h"
#include <algorithm>

// what the window's last frames cost, what they were for and what makes the next one come. the frames are the ones of
// core/costs.h, they're counted while this shows

using namespace celosia;
using core::costs::t_frame;
using style::t_tone;
using style::tones::e_role;

static constexpr double every = 0.1; // seconds between two looks at it, numbers that change faster can't be read

// where the time went. the colors can be told apart by everyone, also next to each other
static const struct t_series { const char* name, * about; float t_frame::* at; t_color color; } series[] = {
    { "Building", "What the app and its widgets do for a frame", &t_frame::build, t_color(0x33, 0x8C, 0xED) },
    { "Comparing", "Finding what looks different than before, only that is drawn again", &t_frame::compare, t_color(0xE7, 0x66, 0x24) },
    { "Drawing", "Giving it to the graphics card, and waiting for it when it can't keep up", &t_frame::draw, t_color(0x00, 0xA8, 0x88) },
    { "Graphics card", "How long the card worked on it, meanwhile the app goes on", &t_frame::gpu, t_color(0xD2, 0x8E, 0x05) },
};
static constexpr int of_processor = 3; // the first ones, one after the other

static float total(const t_frame& frame) { return frame.build + frame.compare + frame.draw; }

static std::string milliseconds(double ms) { return tools::number(ms, ms < 1.0 ? 3 : ms < 100.0 ? 2 : 0) + " ms"; }

static std::string share_of(float part, float all) {
    const float percent = part / all * 100.f;
    return percent > 0.f && percent < 0.05f ? "under 0.1 %" : tools::number(percent, percent > 0.f && percent < 10.f ? 1 : 0) + " %";
}

static float nice(float value) { // the next of 1, 2, 5, 10, 20 and so on
    const float below = powf(10.f, floorf(log10f(larger(value, 1e-6f))));
    for (const float step : { 1.f, 2.f, 5.f })
        if (value <= below * step * 1.0001f)
            return below * step;
    return below * 10.f;
}

namespace {
    struct t_cause { // what makes another frame come
        const char* what = nullptr; // see core::costs::t_frame::t_cause
        t_id item = 0;
        int frames = 0;             // in how many of the last second's it did
        float in = 0.f;             // the longest it left until then
        int often() const { return in > 0.f ? clamp((int)rounded(1.f / in), 1, frames) : frames; } // a second. it may have asked for one later than the ones that came
        std::string name, kind;
    };
    struct t_spread { float middle = 0.f, worst = 0.f; };

    class t_costs final : public tools::t_page {
    public:
        void draw() override;
        void leave() override;
    private:
        std::vector<t_frame> frames; // the ones that are kept, a while longer when one is looked at
        std::vector<float> sorted;
        double looked = -1.0;        // the last time, by ui::time
        double picked = 0.0;         // the frame that was clicked, by t_frame::at. 0 when there's none
        int under_mouse = -1;        // the one the mouse is on, in frames
        int shown = 0;               // how many of them there's room for in the graph
        std::vector<t_cause> causes;
        std::vector<t_id> different; // what looks different each time without saying that it will
        std::unordered_map<t_id, std::pair<std::string, const char*>> names; // of items, and what kind they are
        double described = -1.0;     // when the app's window was the last time, which has the names
        int built = 0, drawn = 0;    // in the last second
        float busy = 0.f;            // how much of it
        t_vec2 pixels;               // of the app's window
        float refresh = 0.f, scale = 1.f;

        void look();
        void find_causes();
        template<class F> t_spread spread(const F& f, bool only_drawn); // of the ones in the graph
        const t_frame* chosen() const;
        void graph(const char* label, int first, int count, float height);
        void table();
        void row(const char* name, const char* about, const t_color* color, std::initializer_list<std::string> values);
        void map();
        std::string report();
    };
}

template<class F> static void last_second(const std::vector<t_frame>& frames, const F& f) {
    if (!frames.empty())
        for (auto frame = frames.rbegin(); frame != frames.rend() && frame->at > frames.back().at - 1.0; ++frame)
            f(*frame);
}

static bool by_itself(const t_frame& frame) { // it looked different, and nothing said that it goes on
    return frame.changed && std::none_of(frame.causes, frame.causes + frame.cause_count, [](const t_frame::t_cause& cause) { return cause.in <= 0.f; });
}

static t_cause& add(std::vector<t_cause>& causes, const char* what, t_id item, int frames) {
    const auto at = std::find_if(causes.begin(), causes.end(), [&](const t_cause& other) { return other.what == what && other.item == item; });
    t_cause& cause = at != causes.end() ? *at : causes.emplace_back(t_cause{ what, item });
    cause.frames += frames;
    return cause;
}

static std::string text_of(const t_cause& cause) {
    return cause.name.empty() ? cause.kind.empty() ? "something without a name" : cause.kind : cause.name + (cause.kind.empty() ? "" : ", " + cause.kind);
}

static std::string how_often(const t_cause& cause) { return std::to_string(cause.often()) + " a second"; }

static const char* kind_of(accessibility::e_role role) {
    static const char* const kinds[] = { "the window", "a group", "a text", "an image", "a button", "a checkbox", "a toggle", "a slider", "a number", "a text box", "a progress bar",
        "a combo", "a color", "a list", "an option", "a row", "choices", "a choice", "tabs", "a tab", "a menu", "a menu item", "a dialog", "a message", "a heading", "a link" };
    static_assert(count(kinds) == (int)accessibility::e_role::link + 1);
    return kinds[(int)role];
}

const t_frame* t_costs::chosen() const {
    if (under_mouse >= 0 && under_mouse < (int)frames.size())
        return &frames[under_mouse];
    const auto at = std::find_if(frames.begin(), frames.end(), [this](const t_frame& frame) { return frame.at == picked; });
    return at != frames.end() ? &*at : nullptr;
}

template<class F> t_spread t_costs::spread(const F& f, bool only_drawn) {
    sorted.clear();
    for (size_t i = frames.size() - smaller(frames.size(), (size_t)larger(shown, 1)); i < frames.size(); i++)
        if (frames[i].drawn || !only_drawn)
            sorted.push_back(f(frames[i]));
    if (sorted.empty())
        return {};
    std::sort(sorted.begin(), sorted.end());
    return { sorted[sorted.size() / 2], sorted.back() };
}

void t_costs::find_causes() {
    causes.clear();
    built = drawn = 0;
    busy = 0.f;
    int changed = 0; // without anything saying so
    last_second(frames, [&](const t_frame& frame) {
        const int count = 1 + frame.left_out;
        built += count;
        drawn += frame.drawn ? count : 0;
        changed += by_itself(frame) ? count : 0;
        busy += total(frame) / 1000.f * (float)count;
        for (int i = 0; i < frame.cause_count; i++) {
            t_cause& cause = add(causes, frame.causes[i].what, frame.causes[i].item, count);
            cause.in = larger(cause.in, frame.causes[i].in);
        }
    });
    if (changed > 0)
        for (const t_id item : different)
            add(causes, nullptr, item, 0).frames = changed;
    if (changed > 0 && different.empty())
        add(causes, "something that isn't a widget", 0, changed);
}

void t_costs::look() { // at what the app's window did
    const tools::t_there there;
    core::costs::count(true);
    const std::vector<t_frame>& now = core::costs::frames();
    if (under_mouse < 0 && picked == 0.0) // it stands still while one is looked at
        frames.assign(now.end() - smaller(now.size(), (size_t)core::costs::most), now.end());
    pixels = whole(ui::display_size * ui::framebuffer_scale + t_vec2(0.5f, 0.5f));
    refresh = platform::frame_time();
    scale = style::scale;

    // what items are called, and which ones look different each time, is only found when it's asked for. it is once a second while there's something to say
    if (described >= 0.0 && core::costs::describing == 0) {
        const accessibility::t_tree& tree = accessibility::tree();
        different = core::costs::different;
        const auto name = [&](t_id item) {
            if (const accessibility::t_node* const node = item ? tree.find(item) : nullptr)
                names[item] = { node->name, kind_of(node->role) };
        };
        for (const t_id item : different)
            name(item);
        for (const t_cause& cause : causes)
            name(cause.item);
    }
    find_causes();
    if (!causes.empty() && (described < 0.0 || ui::time - described >= 1.0)) {
        described = ui::time;
        core::costs::describe();
    }

    for (t_cause& cause : causes)
        if (cause.what)
            cause.name = cause.what, cause.kind = effects::find(cause.what) ? "a shader that moves" : "";
        else if (const auto known = names.find(cause.item); known != names.end())
            cause.name = known->second.first, cause.kind = known->second.second;
    std::stable_sort(causes.begin(), causes.end(), [](const t_cause& a, const t_cause& b) { return a.often() > b.often(); });
}

void t_costs::leave() {
    const tools::t_there there;
    core::costs::count(false);
    frames.clear();
    described = looked = -1.0;
}

void t_costs::graph(const char* label, int first, int count, float height) { // a bar for each frame, the newest at the end
    const auto value = [&](const t_frame& frame) {
        float sum = 0.f;
        for (int i = first; i < first + count; i++)
            sum += frame.*series[i].at;
        return sum;
    };
    const t_spread all = spread(value, false);
    const float top = nice(larger((sorted.empty() ? 0.f : sorted[sorted.size() * 3 / 4]) * 2.f, 0.02f)); // some that take far longer are cut off, otherwise there's nothing to see of the rest
    const widgets::t_custom w = widgets::custom(label, { .size = { 0.f, height }, .role = accessibility::e_role::image, .label = false });
    accessibility::name((std::string(render::text::label_end(label) == label ? "" : std::string(label, render::text::label_end(label)) + ", ") + milliseconds(all.middle) + " in the middle, " + milliseconds(all.worst) + " at worst").c_str());
    const float pitch = rounded(3.f * style::scale), thick = larger(pitch - larger(rounded(style::scale), 1.f), 1.f), line = larger(1.f, rounded(style::scale));
    const int room = (int)(w.frame.width() / pitch);
    if (first == 0)
        shown = clamp(room, 1, core::costs::most);
    if (!w.visible)
        return;
    const t_rect& area = w.frame;
    w.drawlist->fill_rect(area.min, area.max, t_tone(style::tones::text).alpha(0.03f), (float)style::general::rounding);
    w.drawlist->fill_rect(t_vec2(area.min.x, area.min.y), t_vec2(area.max.x, area.min.y + line), t_tone(style::tones::text).alpha(0.1f));

    const int from = larger((int)frames.size() - smaller(room, core::costs::most), 0), there = (int)frames.size() - from;
    const float begin = area.max.x - (float)there * pitch;
    int over = -1;
    if (w.hovered > 0.f && area.contains(input::mouse_pos()) && core::over_last())
        over = from + (int)floorf((input::mouse_pos().x - begin) / pitch);
    if (over >= from && over < (int)frames.size())
        under_mouse = over;
    if (w.pressed)
        picked = under_mouse >= 0 && frames[under_mouse].at != picked ? frames[under_mouse].at : 0.0;
    const t_frame* const one = chosen();
    for (int i = from; i < (int)frames.size(); i++) {
        const float x = begin + (float)(i - from) * pitch;
        if (one == &frames[i])
            w.drawlist->fill_rect(t_vec2(x - line, area.min.y), t_vec2(x + thick + line, area.max.y), t_tone(style::tones::text).alpha(0.2f));
        float y = area.max.y;
        for (int s = first; s < first + count; s++) {
            const float next = larger(y - frames[i].*series[s].at / top * area.height(), area.min.y);
            if (y - next > 0.25f)
                w.drawlist->fill_rect(t_vec2(x, rounded(next)), t_vec2(x + thick, larger(rounded(y), rounded(next) + 1.f)), series[s].color);
            y = next;
        }
        if (value(frames[i]) > top) // it goes on
            w.drawlist->fill_rect(area.min + t_vec2(x - area.min.x, 0.f), t_vec2(x + thick, area.min.y + line * 3.f), t_tone(style::tones::text));
    }
    char most[32];
    snprintf(most, sizeof(most), "%g ms", top);
    tools::text(area.min + t_vec2(whole(6.f * style::scale), whole(3.f * style::scale)), most, tools::faint());
}

void t_costs::row(const char* name, const char* about, const t_color* color, std::initializer_list<std::string> values) { // the values are columns at its end
    const float line = core::font_size(), column = whole(line * 6.f), width = core::room().x;
    const t_vec2 pos = core::cursor();
    const t_rect rect(pos, pos + t_vec2(width, line));
    core::layout(t_vec2(width, line), 0.f);
    const bool visible = core::add(rect, 0);
    if (accessibility::active) {
        std::string all(name);
        for (const std::string& value : values)
            all += (all.empty() ? "" : ", ") + value;
        accessibility::item(accessibility::e_role::text, "");
        accessibility::name(all.c_str());
    }
    if (visible) {
        const float mark = rounded(line * 0.6f), indent = whole(line * 1.1f);
        const t_tone color_of_text = about ? t_tone(style::tones::text) : tools::faint();
        if (color)
            core::drawlist()->fill_rect(pos + t_vec2(0.f, rounded((line - mark) * 0.5f)), pos + t_vec2(mark, rounded((line - mark) * 0.5f) + mark), *color, 2.f * style::scale);
        float x = rect.max.x;
        for (auto value = values.end(); value != values.begin(); x -= column)
            tools::text(t_vec2(x, pos.y), *--value, color_of_text, 1.f);
        const std::string_view fits = render::text::fitting(name, x + column * 0.5f - pos.x - indent);
        render::text::draw(core::drawlist(), pos + t_vec2(indent, 0.f), color_of_text, fits.data(), fits.data() + fits.size());
    }
    if (about && *about)
        widgets::tooltip(about);
}

void t_costs::table() {
    const t_frame* const one = chosen();
    const auto add = [&](const char* name, const char* about, const t_color* color, const std::string& middle, const std::string& worst, const std::string& this_one) {
        one ? row(name, about, color, { this_one, middle, worst }) : row(name, about, color, { middle, worst });
    };
    add("", nullptr, nullptr, "middle", "worst", "this one");
    for (const t_series& s : series) {
        const t_spread all = spread([&](const t_frame& frame) { return frame.*s.at; }, &s >= &series[2]);
        add(s.name, s.about, &s.color, milliseconds(all.middle), milliseconds(all.worst), one ? milliseconds(one->*s.at) : "");
    }
    tools::space(2.f);
    const float area = larger(pixels.x * pixels.y, 1.f);
    const struct { const char* name, * about; int t_frame::* at; bool share; } counts[] = {
        { "Drawn again", "How much of the window looked different", &t_frame::pixels, true },
        { "Copied for glass", "What's behind something that is blurred has to be copied for it", &t_frame::copied, true },
        { "Draw calls", "So many times the graphics card is told to draw something", &t_frame::draws, false },
        { "Shader switches", "To effects with a shader of their own and back, each interrupts the rest", &t_frame::switches, false },
    };
    for (const auto& c : counts) {
        const auto text = [&](float value) { return c.share ? share_of(value, area) : tools::number(value, 0); };
        const t_spread all = spread([&](const t_frame& frame) { return (float)(frame.*c.at); }, true);
        add(c.name, c.about, nullptr, text(all.middle), text(all.worst), one ? text((float)(one->*c.at)) : "");
    }
}

void t_costs::map() { // where the window was drawn again, in the frame that's looked at or lately
    if (pixels.x <= 0.f || pixels.y <= 0.f)
        return;
    const float width = smaller(core::room().x, 240.f * style::scale), height = smaller(width * pixels.y / pixels.x, 160.f * style::scale);
    const widgets::t_custom w = widgets::custom("##map", { .size = { height * pixels.x / pixels.y / style::scale, height / style::scale }, .role = accessibility::e_role::image, .label = false, .shows_only = true });
    accessibility::name("Where the window was drawn again");
    if (!w.visible)
        return;
    const float line = larger(1.f, rounded(style::scale));
    w.drawlist->fill_rect(w.frame.min, w.frame.max, t_tone(style::tones::text).alpha(0.05f), 2.f * style::scale);
    const t_frame* const one = chosen();
    const double now = frames.empty() ? 0.0 : frames.back().at;
    const auto show = [&](const t_frame& frame, float strength) {
        const t_vec2 to = w.frame.size() / pixels;
        const auto part = [&](t_rect rect) {
            rect.clip_inside(t_rect(t_vec2(), pixels));
            const t_vec2 min = whole(w.frame.min + rect.min * to), max = larger(whole(w.frame.min + rect.max * to + t_vec2(0.99f, 0.99f)), min + t_vec2(line, line));
            w.drawlist->fill_rect(min, max, t_tone(style::tones::accent).alpha(0.35f * strength));
            w.drawlist->rect(min, max, t_tone(style::tones::accent).alpha(0.8f * strength), 0.f, line);
        };
        if (frame.parts.whole)
            part(t_rect(t_vec2(), pixels));
        else
            for (int i = 0; i < frame.parts.count; i++)
                part(frame.parts.rects[i]);
    };
    if (one)
        show(*one, 1.f);
    else // the last one that changed something, faded once it's a while ago
        for (auto frame = frames.rbegin(); frame != frames.rend(); ++frame)
            if (frame->drawn) {
                show(*frame, now - frame->at < 0.5 ? 1.f : 0.4f);
                break;
            }
    w.drawlist->rect(w.frame.min, w.frame.max, t_tone(style::tones::text).alpha(0.25f), 2.f * style::scale, line);
}

std::string t_costs::report() { // all of it as text
    std::string out;
    const auto line = [&](const std::string& text) { out += text + "\n"; };
#ifdef CELOSUI_DEBUG
    const char* const kind = "a debug build, a release build is a lot faster";
#else
    const char* const kind = "a release build";
#endif
    line(platform::gpu_name + ", " + tools::number(pixels.x, 0) + " x " + tools::number(pixels.y, 0) + " pixels at scale " + tools::number(scale, 2) + (refresh > 0.f ? ", " + tools::number(1.f / refresh, 0) + " Hz" : "") + ", " + kind);
    line("in the last second: " + std::to_string(built) + " frames built, " + std::to_string(drawn) + " of them drawn, " + tools::number(busy * 100.f, 1) + "% of a processor core");
    const auto add = [&](const char* name, const std::string& middle, const std::string& worst) {
        std::string text(name);
        text.resize(larger(text.size(), (size_t)20), ' ');
        text += std::string(larger(12 - (int)middle.size(), 0), ' ') + middle + std::string(larger(14 - (int)worst.size(), 0), ' ') + worst;
        line(text);
    };
    add("", "middle", "worst");
    for (const t_series& s : series) {
        const t_spread all = spread([&](const t_frame& frame) { return frame.*s.at; }, &s >= &series[2]);
        add(s.name, milliseconds(all.middle), milliseconds(all.worst));
    }
    const float area = larger(pixels.x * pixels.y, 1.f);
    const auto share = [&](float value) { return share_of(value, area); };
    const t_spread again = spread([](const t_frame& frame) { return (float)frame.pixels; }, true), copied = spread([](const t_frame& frame) { return (float)frame.copied; }, true);
    const t_spread draws = spread([](const t_frame& frame) { return (float)frame.draws; }, true), switches = spread([](const t_frame& frame) { return (float)frame.switches; }, true);
    add("Drawn again", share(again.middle), share(again.worst));
    add("Copied for glass", share(copied.middle), share(copied.worst));
    add("Draw calls", tools::number(draws.middle, 0), tools::number(draws.worst, 0));
    add("Shader switches", tools::number(switches.middle, 0), tools::number(switches.worst, 0));
    for (const t_cause& cause : causes)
        line("kept awake by " + text_of(cause) + ": " + how_often(cause));
    return out;
}

void t_costs::draw() {
    if (looked < 0.0 || ui::time - looked >= every) {
        look();
        looked = ui::time;
    }
    under_mouse = -1;
    ui::animate_in((float)larger(looked + every - ui::time, 0.001));

    const bool rests = drawn == 0;
    tools::heading(rests ? "At rest" : (std::to_string(drawn) + (drawn == 1 ? " frame a second" : " frames a second")).c_str());
    const std::string share = tools::number(busy * 100.f, busy < 0.1f ? 1 : 0) + "% of a processor core";
    tools::explain(rests ? (share + ", for looking " + std::to_string(built) + " times a second whether the app has something new").c_str()
        : (share + (built > drawn ? ". " + std::to_string(built - drawn) + (built - drawn == 1 ? " more looked like the one before and wasn't drawn" : " more looked like the one before and weren't drawn") : "")).c_str());
    tools::space(2.f);
    graph("The processor##graph", 0, of_processor, 90.f);
    graph("The graphics card##graph", of_processor, 1, 36.f);
    table();

    tools::heading("What makes the next frame come");
    if (causes.empty())
        tools::explain("Nothing, it waits until something comes in");
    for (const t_cause& cause : causes)
        row(text_of(cause).c_str(), "", nullptr, { how_often(cause) });
    tools::heading("Where it was drawn again");
    map();
    tools::space(4.f);
    if (widgets::button("Copy as text")) {
        platform::set_clipboard(report());
        widgets::toast("Copied", widgets::toast_success, 2.f);
    }
}

std::unique_ptr<tools::t_page> celosia::tools::costs_page() { return std::make_unique<t_costs>(); }
