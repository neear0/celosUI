#include "../ui.h"

// png only and no file access: images come from memory compiled into the binary, like the fonts
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 4096
#define STBI_ASSERT(x) IM_ASSERT(x)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "../../external/stb/stb_image.h"

static std::unordered_map<std::string, std::vector<unsigned char>> pngs; // what the images were made from, for restore()

bool celosia::resources::images::add(const std::string& name, const unsigned char* png, int png_size) {
    int width, height;
    unsigned char* rgba = stbi_load_from_memory(png, png_size, &width, &height, nullptr, 4);
    if (!rgba)
        return false;
    const t_texture texture = platform::create_texture(rgba, width, height, false);
    stbi_image_free(rgba);
    if (!texture)
        return false;

    if (const auto it = map.find(name); it != map.end())
        platform::destroy_texture(it->second.texture);
    map[name] = { texture, t_vec2((float)width, (float)height) };
    pngs[name].assign(png, png + png_size);
    return true;
}

const celosia::resources::images::t_image& celosia::resources::images::get(std::string_view name) {
    static const t_image none;
    const auto it = map.find(name);
    return it != map.end() ? it->second : none;
}

void celosia::resources::images::restore() {
    for (const auto& [name, png] : pngs) {
        int width, height;
        if (unsigned char* rgba = stbi_load_from_memory(png.data(), (int)png.size(), &width, &height, nullptr, 4)) {
            platform::update_texture(get(name).texture, rgba, width, 0, 0, width, height);
            stbi_image_free(rgba);
        }
    }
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
    pngs.clear();
}
