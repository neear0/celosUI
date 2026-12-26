#include "../ui.h"

std::string celosia::platform::name_of_app() { return app_name.empty() ? opened_as : app_name; }

std::string celosia::platform::id_of_app() {
    if (!app_id.empty())
        return app_id;
    std::string out;
    for (const char c : name_of_app()) {
        const char low = c >= 'A' && c <= 'Z' ? (char)(c + 0x20) : c;
        out += (low >= 'a' && low <= 'z') || (low >= '0' && low <= '9') ? low : '-';
    }
    return out;
}

celosia::platform::t_icon::t_icon(const unsigned char* png, int png_size) {
    rgba = resources::images::decode(png, png_size, &width, &height);
}

celosia::platform::t_icon celosia::platform::t_icon::sized(int size) const {
    const int longer = larger(width, height);
    size = smaller(size, longer);
    t_icon out(std::vector<unsigned char>((size_t)size * size * 4), size, size);
    if (size <= 0)
        return out;
    const float step = (float)longer / size; // of its own pixels
    const float left = (longer - width) * -0.5f, top = (longer - height) * -0.5f; // it's in the middle
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) { // the average of what's under the pixel, each as much as can be seen of it
            const t_rect under(left + x * step, top + y * step, left + (x + 1) * step, top + (y + 1) * step);
            float sums[4] = {};
            for (int v = larger((int)std::floor(under.min.y), 0); v < smaller((int)std::ceil(under.max.y), height); v++)
                for (int u = larger((int)std::floor(under.min.x), 0); u < smaller((int)std::ceil(under.max.x), width); u++) {
                    const unsigned char* const pixel = &rgba[((size_t)v * width + u) * 4];
                    const float part = (smaller(u + 1.f, under.max.x) - larger((float)u, under.min.x)) * (smaller(v + 1.f, under.max.y) - larger((float)v, under.min.y)) * pixel[3];
                    for (int c = 0; c < 3; c++)
                        sums[c] += pixel[c] * part;
                    sums[3] += part;
                }
            unsigned char* const to = &out.rgba[((size_t)y * size + x) * 4];
            for (int c = 0; c < 3 && sums[3] > 0.f; c++)
                to[c] = (unsigned char)(smaller(sums[c] / sums[3], 255.f) + 0.5f);
            to[3] = (unsigned char)(smaller(sums[3] / (step * step), 255.f) + 0.5f);
        }
    return out;
}
