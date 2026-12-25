#include "../ui.h"

// png only and no file access: images come from memory compiled into the binary, like the fonts
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 4096
#define STBI_ASSERT(x) assert(x)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "../../external/stb/stb_image.h"

static bool complete(const unsigned char* png, int size) { // it has all its parts. what's in them only shows once it's decoded
    for (int at = 8; size - at >= 12;) {
        const uint32_t length = (uint32_t)png[at] << 24 | png[at + 1] << 16 | png[at + 2] << 8 | png[at + 3];
        if (length > (uint32_t)(size - at - 12))
            return false;
        if (!memcmp(png + at + 4, "IEND", 4))
            return true;
        at += 12 + (int)length;
    }
    return false;
}

bool celosia::resources::images::add(const std::string& name, const unsigned char* png, int png_size) {
    int width, height;
    if (!complete(png, png_size) || !stbi_info_from_memory(png, png_size, &width, &height, nullptr))
        return false;
    const t_texture texture = platform::create_texture(width, height, [name, file = std::make_shared<const std::vector<unsigned char>>(png, png + png_size)] {
        int width, height;
        std::vector<unsigned char> pixels = decode(file->data(), (int)file->size(), &width, &height);
        if (pixels.empty())
            std::cerr << "[images] \"" + name + "\" can't be decoded\n";
        return pixels;
    });
    if (const auto it = map.find(name); it != map.end())
        platform::destroy_texture(it->second.texture);
    map[name] = { texture, t_vec2((float)width, (float)height) };
    return true;
}

const celosia::resources::images::t_image& celosia::resources::images::get(std::string_view name) {
    static const t_image none;
    const auto it = map.find(name);
    return it != map.end() ? it->second : none;
}

std::vector<unsigned char> celosia::resources::images::decode(const unsigned char* png, int png_size, int* width, int* height) {
    unsigned char* rgba = stbi_load_from_memory(png, png_size, width, height, nullptr, 4);
    if (!rgba)
        return {};
    std::vector<unsigned char> pixels(rgba, rgba + (size_t)*width * *height * 4);
    stbi_image_free(rgba);
    return pixels;
}

void celosia::resources::images::clear() {
    for (const auto& [name, image] : map)
        platform::destroy_texture(image.texture);
    map.clear();
    if (pictures::free_all)
        pictures::free_all();
}
