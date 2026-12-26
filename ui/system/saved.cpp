#include "../ui.h"
#include "as_text.h"
#include "folders.h"
#include "paths.h"
#include "saved.h"
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <mutex>
#include <optional>
#include <system_error>
#include <thread>
#include <utility>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

using namespace celosia;
using t_clock = std::chrono::steady_clock;

namespace {
    struct t_file {
        bool read = false;
        std::string path;
        t_by_name<std::string> values;
        std::string memory;
    };
    struct t_changes {
        std::string about;                                        // the comment that a new file starts with
        std::map<std::string, std::optional<std::string>> values; // by their name. nothing is for a line that goes away
    };
    struct t_writer { // the thread that writes, while there's something to write
        std::mutex guard;
        std::condition_variable ends_now;
        std::map<std::string, t_changes> files; // by their path. what couldn't be written stays, for the next change or the app's end
        t_clock::time_point due, latest;
        bool running = false, ends = false;
        std::thread thread;
    };
}
static constexpr std::chrono::seconds quiet(1), at_most(5); // after a change, while others may follow
static t_file files[2];
static bool only_memory = false;
static t_writer& writer = *new t_writer; // the thread may go on when the app ends without platform::destroy()

#ifdef _WIN32
static constexpr int tries = 10; // somebody else may have the file open for a moment, a virus scanner for example
#else
static constexpr int tries = 1;
#endif

static bool until_it_works(const std::function<bool()>& f) {
    for (int i = 0; i < tries; i++) {
        if (i > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (f())
            return true;
    }
    return false;
}

static bool read_whole(const std::filesystem::path& path, std::string* text) { // true with nothing in it when there's no such file
    std::error_code error;
    return until_it_works([&] { return read_file(utf8_of(path), text) || (!std::filesystem::exists(path, error) && !error); });
}

std::string celosia::saved::path(e_file file) {
    std::string& path = files[file].path; // it stays where it was read
    if (path.empty())
        path = tidy(path_of(platform::folder_for(file == settings ? platform::for_settings : platform::for_state)) / (file == settings ? "settings.txt" : "windows.txt"));
    return path;
}

void celosia::saved::in_memory(bool now) { only_memory = now; }
const std::string& celosia::saved::memory(e_file file) { return files[file].memory; }
void celosia::saved::start_with(e_file file, std::string text) { files[file] = { .memory = std::move(text) }; }

static t_file& read(saved::e_file file) {
    t_file& from = files[file];
    if (std::exchange(from.read, true))
        return from;
    std::string text = from.memory;
    if (!only_memory && !read_whole(path_of(saved::path(file)), &text))
        std::cerr << "[settings] " << saved::path(file) << " can't be read" << std::endl;
    std::string_view left = text;
    if (left.starts_with("\xEF\xBB\xBF")) // some editors start a file with it
        left.remove_prefix(3);
    while (!left.empty())
        if (const as_text::t_line line = as_text::read_line(as_text::take_line(left)); line.there)
            from.values[line.name] = line.value;
    return from;
}

const std::string* celosia::saved::find(e_file file, std::string_view name) {
    const t_file& in = read(file);
    const auto it = in.values.find(name);
    return it != in.values.end() ? &it->second : nullptr;
}

void celosia::saved::each(e_file file, const std::function<void(const std::string& name, const std::string& value)>& f) {
    for (const auto& [name, value] : read(file).values)
        f(name, value);
}

std::string celosia::saved::changed(std::string text, std::string_view name, const std::string* value) {
    const bool windows_ends = text.find("\r\n") != text.npos;
    std::string line;
    if (value) {
        as_text::write_name(line, name);
        ((line += " = ") += *value) += windows_ends ? "\r\n" : "\n";
    }
    std::string_view left = text;
    if (left.starts_with("\xEF\xBB\xBF"))
        left.remove_prefix(3);
    size_t first = text.npos;
    while (!left.empty()) {
        const std::string_view here = as_text::take_line(left);
        if (const as_text::t_line old = as_text::read_line(here); !old.there || old.name != name)
            continue;
        const size_t at = here.data() - text.data(), after = text.size() - at - here.size();
        text.replace(at, here.size(), first == text.npos ? line : ""); // it's there once
        first = smaller(first, at);
        left = std::string_view(text).substr(text.size() - after);
    }
    if (first == text.npos && !line.empty()) {
        if (!text.empty() && text.back() != '\n')
            text += windows_ends ? "\r\n" : "\n";
        text += line;
    }
    return text;
}

static bool write_whole(const std::filesystem::path& path, const std::string& text) { // onto the disk
#ifdef _WIN32
    FILE* const file = _wfopen(path.c_str(), L"wb");
    const auto finish = [](FILE* file) { return _commit(_fileno(file)); };
#else
    FILE* const file = fopen(path.c_str(), "wb");
    const auto finish = [](FILE* file) { return fsync(fileno(file)); };
#endif
    if (!file)
        return false;
    const bool all = fwrite(text.data(), 1, text.size(), file) == text.size() && fflush(file) == 0 && finish(file) == 0;
    return fclose(file) == 0 && all;
}

static bool change_file(const std::string& file, const t_changes& changes) {
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path given = path_of(file), linked = fs::canonical(given, error); // a link stays one, some keep all of their settings in another folder
    const fs::path path = error ? given : linked;
    const bool is_new = !fs::exists(path, error);
    if (is_new)
        make_folder(utf8_of(path.parent_path()));
    std::string before;
    if (!read_whole(path, &before)) { // what's in there would be lost
        std::cerr << "[settings] " << file << " can't be read, so it isn't written" << std::endl;
        return false;
    }
    std::string text = is_new ? changes.about : before;
    for (const auto& [name, value] : changes.values)
        text = saved::changed(std::move(text), name, value ? &*value : nullptr);
    if (text == before)
        return true;
    fs::path made = path; // first a file next to it, so there's always a whole one. the app may run twice
    made += "." + std::to_string(t_clock::now().time_since_epoch().count()) + ".new";
    bool ok = write_whole(made, text);
    if (ok && !is_new)
        fs::permissions(made, fs::status(path, error).permissions(), error);
    if (ok && until_it_works([&] { return fs::rename(made, path, error), !error; }))
        return true;
    fs::remove(made, error);
    std::cerr << "[settings] " << file << " can't be written" << std::endl;
    return false;
}

static void write_files() { // the thread
    std::unique_lock lock(writer.guard);
    for (bool works = true; works && !writer.files.empty(); ) {
        for (;;) {
            const t_clock::time_point due = smaller(writer.due, writer.latest);
            if (writer.ends || t_clock::now() >= due)
                break;
            writer.ends_now.wait_until(lock, due);
        }
        std::map<std::string, t_changes> files = std::exchange(writer.files, {});
        lock.unlock();
        std::erase_if(files, [](const auto& one) { return change_file(one.first, one.second); });
        lock.lock();
        works = files.empty();
        for (auto& [path, changes] : files) {
            t_changes& newer = writer.files[path];
            newer.about = changes.about;
            newer.values.merge(changes.values);
        }
    }
    writer.running = false;
}

void celosia::saved::set(e_file file, std::string_view name, const std::string* value) {
    t_file& in = read(file);
    if (value)
        in.values[name] = *value;
    else if (const auto it = in.values.find(name); it != in.values.end())
        in.values.erase(it);
    if (only_memory) {
        in.memory = changed(std::move(in.memory), name, value);
        return;
    }
    const std::string to = path(file);
    const std::lock_guard lock(writer.guard);
    const t_clock::time_point now = t_clock::now();
    if (writer.files.empty() || !writer.running)
        writer.latest = now + at_most;
    writer.due = now + quiet;
    t_changes& changes = writer.files[to];
    const std::string name_of_app = platform::name_of_app().empty() ? platform::id_of_app() : platform::name_of_app();
    changes.about = (file == settings ? "# what's set in " + name_of_app : "# where " + name_of_app + " has its windows") + ". it can be changed here while that isn't running\n";
    changes.values.insert_or_assign(std::string(name), value ? std::optional(*value) : std::nullopt);
    if (writer.running)
        return;
    if (writer.thread.joinable())
        writer.thread.join();
    writer.running = true;
    writer.thread = std::thread(write_files);
    platform::at_end(write_now);
}

void celosia::saved::write_now() {
    bool again = false;
    {
        const std::lock_guard lock(writer.guard);
        writer.ends = true;
        again = !writer.running;
    }
    writer.ends_now.notify_all();
    if (writer.thread.joinable())
        writer.thread.join();
    if (again)
        write_files();
    writer.ends = false;
}

static const ui::t_kept kept(ui::of_app, files);
