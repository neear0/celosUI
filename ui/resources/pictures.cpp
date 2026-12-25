#include "../ui.h"
#include "loading.h"
#include "read_picture.h"
#include <algorithm>
#include <chrono>
#include <thread>

// which pictures are known, and in which sizes they're there. one is made for the very size it's shown at, nothing is sharper or
// smaller. so it's read again when that changes: at once when what's there is far too small, otherwise when the size has stayed the
// same for a moment, and what's there is drawn larger or smaller until then

using namespace celosia;
using namespace celosia::resources;
using t_clock = std::chrono::steady_clock;

namespace {
    struct t_size {
        int width = 0, height = 0;
        t_texture texture = nullptr;
        bool opaque = true;
        bool old = false;   // the file changed since
        std::unique_ptr<t_loading<reading::t_pixels>> loading;
        double since = 0.0; // it's asked for in every frame since then, ui::time
        uint64_t shown = 0; // the last frame that asked for it, or drew it in place of another
    };
    struct t_known {
        std::string path;
        std::unique_ptr<t_loading<reading::t_head>> finding;
        reading::t_head head;
        bool failed = false;
        uint64_t ui = 0, asked = 0; // the last one that did, and in which frame
        uint64_t shown = 0;         // the last frame that didn't only ask for its size
        uint64_t resized = 0;       // the last frame that asked for a size which the one before didn't
        std::vector<std::unique_ptr<t_size>> sizes;
    };
}
static t_by_name<t_known> all;
static std::vector<t_known*> busy; // something of them is being read
static size_t bytes = 0;           // of the textures
static int longest = 8192;         // side of a texture, less when the graphics card can't
static int devices = 0;
static uint64_t frames = 0, uis = 0; // of all windows
static uint64_t ui_number = 0, now = 0, before = 0; // of this one, its frame and the one before
static int frame = -1;
static t_clock::duration waited = {}; // in this frame
static size_t uploaded = 0;

static constexpr auto longest_wait = std::chrono::milliseconds(2); // in a frame
static constexpr size_t most_uploaded = size_t(16) << 20;          // bytes in a frame, when it's more than one
static constexpr size_t most_pixels = size_t(1) << 25;             // of a texture
static constexpr float steady = 0.2f;                              // seconds until a size counts as one that stays

celosia::resources::pictures::t_from::t_from(const widgets::t_file& file) : path(file.path) {
    if (path.empty())
        contents = file.contents.data(), size = file.contents.size();
}

static bool waits() { return pictures::wait_offscreen && !platform::on_screen(); }

static void drop(t_size& it) {
    if (it.texture) {
        platform::destroy_texture(it.texture);
        bytes -= (size_t)it.width * it.height * 4;
    }
    it.texture = nullptr;
}

static void free_all() {
    for (auto& [name, one] : all)
        for (const auto& it : one.sizes)
            drop(*it);
    all.clear();
    busy.clear();
}

static void free_some() { // what wasn't shown for the longest time
    while (bytes > pictures::budget) {
        t_size* last = nullptr;
        for (auto& [name, one] : all)
            for (const auto& it : one.sizes)
                if (it->texture && it->shown < before && (!last || it->shown < last->shown))
                    last = it.get();
        if (!last)
            break;
        drop(*last);
    }
}

static void new_frame() {
    if (frame == core::frame())
        return;
    before = frame + 1 == core::frame() ? now : ++frames; // or it had none
    now = ++frames;
    frame = core::frame();
    if (!ui_number)
        ui_number = ++uis;
    waited = {}, uploaded = 0;
    if (devices != platform::devices_restored) { // they're blank
        devices = platform::devices_restored;
        for (auto& [name, one] : all)
            for (const auto& it : one.sizes)
                drop(*it);
    }
    std::erase_if(busy, [](t_known* one) {
        if (one->ui == ui_number && one->asked < before)
            one->finding.reset();
        for (size_t i = 0; i < one->sizes.size() && one->ui == ui_number && one->shown < before; i++)
            one->sizes[i]->loading.reset(); // it went by, or was closed
        return !one->finding && std::none_of(one->sizes.begin(), one->sizes.end(), [](const auto& it) { return it->loading != nullptr; });
    });
    free_some();
    if (all.size() > 4096) // it's quick to find out about them again
        std::erase_if(all, [](const auto& it) {
            const t_known& one = it.second;
            return one.asked < before && std::none_of(one.sizes.begin(), one.sizes.end(), [](const auto& size) { return size->texture || size->loading; }) && !one.finding;
        });
}

template<class T, class F> static std::unique_ptr<t_loading<T>> begin(t_known& one, bool quick, F read) {
    if (std::find(busy.begin(), busy.end(), &one) == busy.end())
        busy.push_back(&one);
    return std::make_unique<t_loading<T>>([read = std::move(read)]() -> T {
        try {
            return read();
        }
        catch (const std::exception& error) { // there's no memory left, or the path isn't one
            std::cerr << std::string("[pictures] ") + error.what() + "\n";
            return {};
        }
    }, ui::wake, quick);
}

// the path, or something that only these contents have: a png and a jpeg end with what depends on all of it
static std::string_view name_of(const pictures::t_from& from, char (&room)[24]) {
    if (!from.contents)
        return from.path;
    uint64_t sum = 14695981039346656037ull;
    const auto add = [&](size_t at, size_t to) {
        for (; at < to; at += 8) {
            uint64_t next = 0;
            memcpy(&next, from.contents + at, smaller<size_t>(to - at, 8));
            sum = (sum ^ next) * 0x9e3779b97f4a7c15ull;
            sum ^= sum >> 29;
        }
    };
    add(0, smaller<size_t>(from.size, 256));
    if (from.size > 256)
        add(larger<size_t>(from.size - 256, 256), from.size);
    memset(room, 0, 8); // no path begins with that
    memcpy(room + 8, &sum, 8);
    memcpy(room + 16, &from.size, 8);
    return { room, sizeof(room) };
}

static void find(t_known& one) {
    one.finding = begin<reading::t_head>(one, true, [path = one.path] { return reading::head(path); });
}

static void load(t_known& one, t_size& it, const pictures::t_from& from) {
    it.loading = begin<reading::t_pixels>(one, false, [path = one.path, contents = std::vector<unsigned char>(from.contents, from.contents + from.size), head = one.head, width = it.width, height = it.height] {
        const std::vector<unsigned char> read = path.empty() ? std::vector<unsigned char>() : reading::bytes(path);
        const std::vector<unsigned char>& bytes = path.empty() ? contents : read;
        return reading::pixels(bytes.data(), bytes.size(), head, width, height);
    });
}

static void take(t_known& one, t_size& it) { // what was read
    const reading::t_pixels read = std::move(it.loading->get());
    it.loading.reset();
    if (read.head.width != one.head.width || read.head.height != one.head.height || read.head.turned != one.head.turned) { // it's another file by now
        one.head = read.head;
        one.failed = !read.head.width;
        for (const auto& size : one.sizes)
            size->old = true;
        return;
    }
    if (read.rgba.empty()) {
        one.failed = true;
        return;
    }
    it.texture = platform::create_texture(read.rgba.data(), it.width, it.height, false);
    if (!it.texture) {
        longest = larger(larger(it.width, it.height) / 2, 1);
        return;
    }
    it.opaque = read.opaque;
    bytes += read.rgba.size();
    uploaded += read.rgba.size();
    for (const auto& size : one.sizes)
        if (size->old && !it.old)
            drop(*size);
}

static t_known* known(const pictures::t_from& from) {
    char room[24];
    const std::string_view name = name_of(from, room);
    if (core::trial) {
        const auto it = all.find(name);
        return it != all.end() ? &it->second : nullptr;
    }
    new_frame();
    auto it = all.find(name);
    if (it != all.end() && it->second.failed && it->second.asked < before) { // it may be there by now
        for (const auto& size : it->second.sizes)
            drop(*size);
        all.erase(it);
        it = all.end();
    }
    t_known& one = it != all.end() ? it->second : all[name];
    pictures::free_all = free_all;
    one.asked = now, one.ui = ui_number;
    if (!one.head.width && !one.failed && !one.finding) {
        one.path = from.path;
        if (from.contents) {
            one.head = reading::head(from.contents, from.size);
            one.failed = !one.head.width;
            return &one;
        }
        find(one);
        // the things around it would have to move when it's known later
        const auto start = t_clock::now();
        while (!waits() && !one.finding->ready() && waited + (t_clock::now() - start) < longest_wait)
            std::this_thread::yield();
        waited += t_clock::now() - start;
    }
    if (one.finding && (waits() || one.finding->ready())) {
        one.head = one.finding->get();
        one.finding.reset();
        one.failed = !one.head.width;
    }
    for (const auto& size : one.sizes) {
        if (!size->loading || !size->loading->ready())
            continue;
        if (uploaded && uploaded + (size_t)size->width * size->height * 4 > most_uploaded)
            ui::animate(); // in the next frame then
        else
            take(one, *size);
    }
    return &one;
}

static int side(const t_size& it) { return larger(it.width, it.height); }

static bool better(const t_size& it, const t_size& than, int goal) { // to show in place of one that's that large
    if (it.old != than.old)
        return than.old;
    const bool enough = side(it) >= goal, other = side(than) >= goal;
    return enough != other ? enough : enough ? side(it) < side(than) : side(it) > side(than);
}

static t_size& add(t_known& one, int width, int height) {
    const t_size* last = nullptr; // of what isn't shown anymore this one stays, it may be needed again
    for (const auto& it : one.sizes)
        if (it->texture && !it->old && it->shown < before && (!last || it->shown > last->shown))
            last = it.get();
    std::erase_if(one.sizes, [&](const auto& it) {
        const bool goes = !it->loading && it->shown < before && it.get() != last;
        if (goes)
            drop(*it);
        return goes;
    });
    t_size& it = *one.sizes.emplace_back(std::make_unique<t_size>());
    it.width = width, it.height = height, it.shown = now;
    return it;
}

pictures::t_picture celosia::resources::pictures::get(const t_from& from, t_vec2 shown) {
    t_picture out;
    t_known* const one = known(from);
    if (!one)
        return out;
    out.failed = one->failed;
    if (one->failed || !one->head.width)
        return out;
    out.size = t_vec2((float)one->head.width, (float)one->head.height);
    if (!(shown.x > 0.f && shown.y > 0.f))
        return out;
    const double across = smaller<double>(shown.x, one->head.width), down = smaller<double>(shown.y, one->head.height);
    const double less = smaller(smaller(1.0, longest / larger(across, down)), sqrt(most_pixels / (across * down)));
    const int width = larger((int)(across * less + 0.5), 1), height = larger((int)(down * less + 0.5), 1), goal = larger(width, height);

    if (!core::trial)
        one->shown = now;
    t_size* exact = nullptr, * best = nullptr;
    bool loading = false;
    for (const auto& it : one->sizes) {
        if (it->width == width && it->height == height && !it->old)
            exact = it.get();
        if (it->texture && (!best || better(*it, *best, goal)))
            best = it.get();
        loading |= it->loading != nullptr;
    }
    if (best && !core::trial)
        best->shown = now;
    if (!core::trial) {
        const bool fresh = !exact || (exact != best && exact->shown < before);
        if (!exact)
            exact = &add(*one, width, height);
        if (fresh)
            exact->since = ui::time;
        exact->shown = now;
        if (!exact->texture && waits()) {
            if (!exact->loading)
                load(*one, *exact, from);
            take(*one, *exact);
            out.failed = one->failed;
        }
        else if (!exact->texture && !exact->loading && !one->finding) { // it can be another file, with another size
            const bool nothing = !best || best->old, too_small = nothing || side(*best) * 1.4f < goal;
            const float left = steady - (float)(ui::time - exact->since);
            if ((nothing && !loading) || (too_small && !fresh) || left <= 0.f)
                load(*one, *exact, from);
            else if (too_small && !loading && one->resized == before) { // it's another one in every frame, this is for some of them
                const float more = smaller(1.41f, smaller(one->head.width / (float)width, one->head.height / (float)height));
                load(*one, add(*one, (int)(width * more), (int)(height * more)), from);
            }
            else if (too_small)
                ui::animate();
            else
                ui::animate_in(left);
        }
        if (fresh)
            one->resized = now;
    }
    if (const t_size* const it = exact && exact->texture ? exact : best) {
        out.texture = it->texture;
        out.opaque = it->opaque;
    }
    return out;
}

t_vec2 celosia::resources::pictures::fitting(t_vec2 size, t_vec2 room, bool fill) {
    if (!(size.x > 0.f && size.y > 0.f))
        return {};
    const float x = room.x / size.x, y = room.y / size.y, scale = fill ? larger(x, y) : smaller(x, y);
    return { larger(rounded(size.x * scale), 1.f), larger(rounded(size.y * scale), 1.f) };
}

void celosia::resources::pictures::changed(std::string_view path) {
    const auto it = all.find(path);
    if (it == all.end())
        return;
    t_known& one = it->second;
    for (const auto& size : one.sizes) {
        size->old = true;
        size->loading.reset();
    }
    one.failed = false;
    find(one);
}

static const celosia::ui::t_kept kept(ui_number, now, before, frame);
