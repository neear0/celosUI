#include "../ui.h"
#include <thread>

// textures, and getting going again when the graphics device is lost: the driver was updated or restarted, or the gpu is gone.
// a t_texture is the address of the renderer's own handle, so it stays the same when everything on the gpu is made again

struct t_held {
    void* native = nullptr; // first, the renderers read it through the t_texture. null while there's no device to have it on
    uint64_t version = 0;   // another one whenever it changes
    int width = 0, height = 0;
    std::vector<unsigned char> pixels; // when it's kept
};
static std::unordered_map<const void*, std::unique_ptr<t_held>> list;
static std::vector<std::unique_ptr<t_held>> destroyed; // the frame that's being built may show them
static uint64_t versions = 0;

static t_held* held(celosia::t_texture texture) {
    const auto it = list.find(texture);
    return it != list.end() ? it->second.get() : nullptr;
}

uint64_t celosia::platform::texture_version(t_texture texture) {
    const t_held* const t = held(texture);
    return t ? t->version : 0;
}

celosia::t_texture celosia::platform::create_texture(const unsigned char* rgba, int width, int height, bool keep) {
    if (!rgba || width <= 0 || height <= 0)
        return nullptr;
    void* const native = device_lost ? nullptr : make_texture(rgba, width, height);
    if (!native && !device_lost) // otherwise it's made along with the others
        return nullptr;
    auto t = std::make_unique<t_held>();
    t->native = native;
    t->version = ++versions;
    t->width = width;
    t->height = height;
    if (keep)
        t->pixels.assign(rgba, rgba + (size_t)width * height * 4);
    const t_texture texture = t.get();
    list[texture] = std::move(t);
    return texture;
}

bool celosia::platform::update_texture(t_texture texture, const unsigned char* rgba, int image_width, int x, int y, int width, int height, bool shows) {
    t_held* const t = held(texture);
    if (!t || x < 0 || y < 0 || width <= 0 || height <= 0 || x + width > t->width || y + height > t->height)
        return false;
    if (shows)
        t->version = ++versions;
    for (int row = y; row < y + height && !t->pixels.empty(); row++)
        memcpy(&t->pixels[((size_t)row * t->width + x) * 4], rgba + ((size_t)row * image_width + x) * 4, (size_t)width * 4);
    return t->native && !device_lost && change_texture(t->native, rgba, image_width, x, y, width, height);
}

void celosia::platform::destroy_texture(t_texture texture) {
    if (const auto it = list.find(texture); it != list.end()) {
        destroyed.push_back(std::move(it->second));
        list.erase(it);
    }
}

void celosia::platform::free_destroyed_textures() {
    for (const auto& t : destroyed)
        if (t->native)
            free_texture(t->native);
    destroyed.clear();
}

void celosia::platform::destroy_textures() {
    while (!list.empty())
        destroy_texture((t_texture)list.begin()->first);
    free_destroyed_textures();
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
        const size_t size = (size_t)t->width * t->height * 4;
        if (t->pixels.empty() && blank.size() < size)
            blank.resize(size);
        t->native = platform::make_texture(t->pixels.empty() ? blank.data() : t->pixels.data(), t->width, t->height);
        if (!t->native)
            return false;
    }
    resources::fonts::restore();
    resources::images::restore();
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
