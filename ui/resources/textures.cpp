#include "loading.h"
#include "../ui.h"
#include <algorithm>
#include <thread>

// textures, and getting going again when the graphics device is lost: the driver was updated or restarted, or the gpu is gone.
// a t_texture is the address of the renderer's own handle, so it stays the same when everything on the gpu is made again

struct t_held {
    void* native = nullptr; // first, the renderers read it through the t_texture. null while there's no device to have it on, or no pixels
    uint64_t version = 0;   // another one whenever it changes
    int width = 0, height = 0;
    int bytes = 4;          // of a pixel
    std::vector<unsigned char> pixels; // when it's kept
    std::function<std::vector<unsigned char>()> make; // where they come from otherwise, if it's there
    std::unique_ptr<celosia::t_loading<std::vector<unsigned char>>> loading; // while make() is at it
};
static std::unordered_map<const void*, std::unique_ptr<t_held>> list;
static std::vector<std::unique_ptr<t_held>> destroyed; // the frame that's being built may show them
static std::vector<t_held*> waiting;                   // of both, for their pixels
static uint64_t versions = 0;

static t_held* held(celosia::t_texture texture) {
    const auto it = list.find(texture);
    return it != list.end() ? it->second.get() : nullptr;
}

uint64_t celosia::platform::texture_version(t_texture texture) {
    const t_held* const t = held(texture);
    return t ? t->version : 0;
}

static celosia::t_texture make(const unsigned char* from, int width, int height, int bytes, bool keep) {
    using namespace celosia::platform;
    if (!from || width <= 0 || height <= 0)
        return nullptr;
    void* const native = device_lost ? nullptr : make_texture(from, width, height, bytes);
    if (!native && !device_lost) // otherwise it's made along with the others
        return nullptr;
    auto t = std::make_unique<t_held>();
    t->native = native;
    t->version = ++versions;
    t->width = width;
    t->height = height;
    t->bytes = bytes;
    if (keep)
        t->pixels.assign(from, from + (size_t)width * height * bytes);
    const celosia::t_texture texture = t.get();
    list[texture] = std::move(t);
    return texture;
}

celosia::t_texture celosia::platform::create_texture(const unsigned char* rgba, int width, int height, bool keep) { return make(rgba, width, height, 4, keep); }

celosia::t_texture celosia::platform::create_mask(const unsigned char* alpha, int width, int height, bool keep) { return make(alpha, width, height, 1, keep); }

bool celosia::platform::remake_texture(t_texture texture, const unsigned char* pixels, int bytes) {
    t_held* const t = held(texture);
    void* const made = t && !device_lost ? make_texture(pixels, t->width, t->height, bytes) : nullptr;
    if (!made)
        return false;
    if (t->native)
        free_texture(t->native);
    t->native = made;
    t->bytes = bytes;
    if (!t->pixels.empty())
        t->pixels.assign(pixels, pixels + (size_t)t->width * t->height * bytes);
    return true;
}

static void load(t_held& t) {
    if (t.loading) // it is already
        return;
    t.loading = std::make_unique<celosia::t_loading<std::vector<unsigned char>>>(t.make);
    waiting.push_back(&t);
}

static void loaded(t_held& t) { // waits for its pixels when they aren't there yet
    using namespace celosia;
    std::vector<unsigned char> pixels = std::move(t.loading->get());
    t.loading.reset();
    std::erase(waiting, &t);
    pixels.resize((size_t)t.width * t.height * 4); // nothing shows when there are none
    t.native = platform::make_texture(pixels.data(), t.width, t.height, 4);
    if (t.native || platform::device_lost)
        return;
    std::cerr << "[textures] no room for one of " << t.width << "x" << t.height << std::endl;
    t.make = nullptr; // it's a blank one now
    t.width = t.height = 1;
    t.native = platform::make_texture(std::array<unsigned char, 4>{}.data(), 1, 1, 4);
    if (!t.native)
        platform::lose_device("there's no memory left");
}

celosia::t_texture celosia::platform::create_texture(int width, int height, std::function<std::vector<unsigned char>()> make) {
    if (!make || width <= 0 || height <= 0)
        return nullptr;
    auto t = std::make_unique<t_held>();
    t->version = ++versions;
    t->width = width;
    t->height = height;
    t->make = std::move(make);
    load(*t);
    const t_texture texture = t.get();
    list[texture] = std::move(t);
    return texture;
}

bool celosia::platform::textures_loading() { return !waiting.empty(); }

void celosia::platform::finish_textures(const t_draw_data* shown) {
    if (waiting.empty() || device_lost)
        return;
    const auto finish = [](const auto& it) {
        if (it != waiting.end())
            loaded(**it);
    };
    const auto finish_one = [&](const void* texture) { finish(std::find(waiting.begin(), waiting.end(), texture)); };
    for (int n = 0; shown && n < shown->lists.size(); n++)
        for (const t_draw& command : shown->lists[n]->draws)
            finish_one(command.texture);
    for (size_t i = 0; shown && i < effects::commands.size(); i++)
        for (const t_texture texture : effects::commands[i].textures)
            finish_one(texture);
    finish(std::find_if(waiting.begin(), waiting.end(), [](const t_held* t) { return t->loading->ready(); }));
}

bool celosia::platform::update_texture(t_texture texture, const unsigned char* rgba, int image_width, int x, int y, int width, int height, bool shows) {
    t_held* const t = held(texture);
    if (!t || x < 0 || y < 0 || width <= 0 || height <= 0 || x + width > t->width || y + height > t->height)
        return false;
    if (t->loading && !device_lost)
        loaded(*t);
    if (shows)
        t->version = ++versions;
    for (int row = y; row < y + height && !t->pixels.empty(); row++)
        memcpy(&t->pixels[((size_t)row * t->width + x) * t->bytes], rgba + ((size_t)row * image_width + x) * t->bytes, (size_t)width * t->bytes);
    return t->native && !device_lost && change_texture(t->native, rgba, image_width, x, y, width, height);
}

void celosia::platform::destroy_texture(t_texture texture) {
    if (const auto it = list.find(texture); it != list.end()) {
        destroyed.push_back(std::move(it->second));
        list.erase(it);
    }
}

void celosia::platform::free_destroyed_textures() {
    for (const auto& t : destroyed) {
        if (t->loading)
            std::erase(waiting, t.get());
        if (t->native)
            free_texture(t->native);
    }
    destroyed.clear();
}

void celosia::platform::destroy_textures() {
    while (!list.empty())
        destroy_texture((t_texture)list.begin()->first);
    free_destroyed_textures();
    loading::end();
}

void celosia::platform::lose_device(const char* why) {
    if (device_lost)
        return;
    std::cerr << "[device] lost: " << why << std::endl;
    device_lost = true;
    ui::redraw(); // the next frame makes it again
}

static bool make_again() {
    using namespace celosia;
    platform::device_lost = false; // or making the textures would wait for it
    if (!platform::renew_device())
        return false;
    std::vector<unsigned char> blank;
    for (const auto& [texture, t] : list) {
        if (t->make) {
            load(*t);
            continue;
        }
        const size_t size = (size_t)t->width * t->height * t->bytes;
        if (t->pixels.empty() && blank.size() < size)
            blank.resize(size);
        t->native = platform::make_texture(t->pixels.empty() ? blank.data() : t->pixels.data(), t->width, t->height, t->bytes);
        if (!t->native)
            return false;
    }
    resources::fonts::restore();
    return !platform::device_lost;
}

void celosia::platform::recover_device() {
    if (!device_lost || ui::display_size.x <= 0.f || ui::display_size.y <= 0.f) // minimized, there's nothing to draw into
        return;
    const auto start = std::chrono::steady_clock::now();
    const auto wait = std::chrono::milliseconds(250), longest = std::chrono::milliseconds(10000); // while a driver is being updated there may be none
    free_destroyed_textures();
    for (;;) {
        for (const auto& [texture, t] : list) {
            if (t->native)
                free_texture(t->native);
            t->native = nullptr;
        }
        if (make_again())
            break;
        device_lost = true;
        if (std::chrono::steady_clock::now() - start > longest) {
            std::cerr << "[device] couldn't be made again" << std::endl;
            std::abort(); // nothing can be drawn anymore
        }
        std::this_thread::sleep_for(wait);
    }
    std::cerr << "[device] made again" << std::endl;
    devices_restored++;
    ui::redraw();
    if (on_device_restored)
        on_device_restored();
}
