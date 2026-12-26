#include "../ui.h"
#include <algorithm>
#include <mutex>

// notifications, the way the app sees them: they go by a name. the platform has somebody who shows them

using namespace celosia;

using t_all = std::vector<std::shared_ptr<platform::t_shown>>;
static t_all all;          // the last one by each name
static t_all& from_threads = *new t_all; // other threads than the ui's sent them. these may still run when the app ends
static std::mutex& adding = *new std::mutex; // of that
static std::atomic<bool> added = false;      // there's something in it

static void add(t_all& to, const std::shared_ptr<platform::t_shown>& shown) {
    std::erase_if(to, [&](const auto& other) { return other->name == shown->name || (other->over && other->answer == -1); });
    to.push_back(shown);
}

static void take_over() {
    if (!added.exchange(false))
        return;
    const std::lock_guard lock(adding);
    for (const auto& shown : from_threads)
        add(all, shown);
    from_threads.clear();
}

std::shared_ptr<platform::t_shown> celosia::platform::notice_of(std::string_view name) {
    take_over();
    const auto it = std::find_if(all.begin(), all.end(), [name](const auto& one) { return one->name == name; });
    return it != all.end() ? *it : nullptr;
}

static void send(const std::shared_ptr<platform::t_shown>& shown) {
    if (platform::on_screen()) // a test looks at it itself, see testing::t_app::notice()
        platform::show_notice(shown);
}

void celosia::platform::notify(std::string_view name, const t_notice& notice) {
    const auto shown = std::make_shared<t_shown>();
    shown->name = name;
    shown->notice = notice;
    if (ui::its_thread) {
        take_over(); // or an older one would take its place
        add(all, shown);
        send(shown);
        return;
    }
    {
        const std::lock_guard lock(adding);
        add(from_threads, shown);
        added = true;
    }
    ui::call([shown] { send(shown); });
}

void celosia::platform::take_back(std::string_view name) {
    if (!ui::its_thread)
        return ui::call([name = std::string(name)] { take_back(name); });
    if (const std::shared_ptr<t_shown> shown = notice_of(name)) {
        std::erase(all, shown);
        if (on_screen())
            hide_notice(name);
    }
}

int celosia::platform::answered(std::string_view name) {
    const std::shared_ptr<t_shown> shown = notice_of(name);
    const int out = shown ? shown->answer.exchange(-1) : -1;
    if (out != -1)
        ui::animate(); // what the app does about it may only show in the next frame
    return out;
}

void celosia::platform::answer(t_shown& shown, int button) {
    shown.answer = button;
    ui::wake();
}

void celosia::platform::miss(const std::shared_ptr<t_shown>& shown) {
    ui::call([shown] {
        const t_notice& notice = shown->notice;
        shown->over = true;
        widgets::toast((notice.title + (notice.title.empty() || notice.text.empty() ? "" : "\n") + notice.text).c_str(), widgets::toast_info, notice.urgent ? FLT_MAX : 8.f, ("notice " + shown->name).c_str());
        attention();
    });
}

static const ui::t_kept kept(ui::of_app, all);
