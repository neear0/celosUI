#include "../ui.h"
#include "../system/paths.h"
#include "read_picture.h"
#include <fstream>
#include <mutex>
#include <numbers>

// photos are far larger than the place they're shown in, so a jpeg isn't made into all of its pixels first: it's in squares of 8x8 that
// are sums of waves, and the averages of a quarter, a 16th or all of a square can be had from those right away. it's the same picture
// as when all of them are averaged

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 65535
#define STBI_ASSERT(x) assert(x)
#define STBI_MALLOC(size) calloc(1, size) // what a broken file leaves out doesn't show something else that was in memory
#define STBI_REALLOC(p, size) realloc(p, size)
#define STBI_FREE(p) free(p)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "../../external/stb/stb_image.h"

using namespace celosia;
using namespace celosia::reading;

static constexpr size_t longest_file = size_t(1) << 30, most_pixels = size_t(1) << 27, most_in_parts = size_t(1) << 28; // a small file can claim to be a huge picture
static constexpr size_t large = size_t(1) << 25; // pixels, only one like that at a time
static constexpr int most_scans = 200;           // of a jpeg that gets sharper with each one

static bool is_jpeg(const unsigned char* file, size_t size) { return size > 3 && file[0] == 0xff && file[1] == 0xd8 && file[2] == 0xff; }

static int turned_in_exif(const unsigned char* exif, size_t size) {
    if (size < 8 || (memcmp(exif, "II*\0", 4) && memcmp(exif, "MM\0*", 4)))
        return 1;
    const bool small_first = exif[0] == 'I';
    const auto number = [&](size_t at, int bytes) {
        uint32_t out = 0;
        for (int i = 0; i < bytes; i++)
            out |= (uint32_t)exif[at + i] << 8 * (small_first ? i : bytes - 1 - i);
        return out;
    };
    const size_t list = number(4, 4);
    if (list > size - 2)
        return 1;
    const uint32_t count = number(list, 2);
    for (size_t i = 0, at = list + 2; i < count && size >= 12 && at <= size - 12; i++, at += 12)
        if (number(at, 2) == 0x0112) {
            const uint32_t turned = number(at + 8, 2);
            return turned >= 1 && turned <= 8 ? (int)turned : 1;
        }
    return 1;
}

static int turned(const unsigned char* file, size_t size) { // looks through a jpeg's parts up to the picture itself
    if (!is_jpeg(file, size))
        return 1;
    for (size_t at = 2; at + 4 <= size && file[at] == 0xff;) {
        const int part = file[at + 1];
        if (part == 0xff) {
            at++;
            continue;
        }
        if (part == 0xda || part == 0xd9)
            break;
        const size_t length = (size_t)file[at + 2] << 8 | file[at + 3]; // with these two bytes
        if (part == 0xe1 && length >= 8 && at + 2 + length <= size && !memcmp(file + at + 4, "Exif\0\0", 6))
            return turned_in_exif(file + at + 10, length - 8);
        at += 2 + length;
    }
    return 1;
}

t_head celosia::reading::head(const unsigned char* file, size_t size) {
    t_head out;
    int width = 0, height = 0;
    if (size > longest_file || !stbi_info_from_memory(file, (int)size, &width, &height, nullptr) || width <= 0 || height <= 0)
        return out;
    if ((size_t)width * height > (is_jpeg(file, size) ? most_in_parts : most_pixels))
        return out;
    out.turned = turned(file, size);
    out.width = out.turned < 5 ? width : height;
    out.height = out.turned < 5 ? height : width;
    return out;
}

static std::vector<unsigned char> beginning(const std::string& path, size_t most) {
    std::vector<unsigned char> out;
    const std::filesystem::path file = path_of(path);
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error)) // reading from a pipe may never end
        return out;
    const uintmax_t size = std::filesystem::file_size(file, error);
    std::ifstream in(file, std::ios::binary);
    if (error || !in)
        return out;
    out.resize((size_t)smaller<uintmax_t>(size, most));
    in.read((char*)out.data(), (std::streamsize)out.size());
    out.resize((size_t)in.gcount());
    return out;
}

std::vector<unsigned char> celosia::reading::bytes(const std::string& path) {
    std::vector<unsigned char> out = beginning(path, longest_file + 1);
    if (out.size() > longest_file)
        out.clear();
    return out;
}

t_head celosia::reading::head(const std::string& path) {
    constexpr size_t enough = size_t(128) << 10;
    const std::vector<unsigned char> file = beginning(path, enough);
    const t_head out = head(file.data(), file.size());
    if (out.width || file.size() < enough || !is_jpeg(file.data(), file.size()))
        return out;
    const std::vector<unsigned char> all = bytes(path); // some cameras put another picture in front
    return head(all.data(), all.size());
}

// the averages of all, or 2x2 or 4x4 parts of a square of 8x8, from the waves it's made of. in each direction it's
// f(x) = sum over u of c(u) * F(u) * cos((2x + 1) * u * pi / 16) / 2 with c(0) = sqrt(1/2). the average of two neighbors is the same with
// another factor cos(u * pi / 16), and the waves above 4 are the ones below it then
namespace {
    struct t_waves {
        float at[8]; // what each one counts, for 4 averages
        float a, b;  // cos(pi / 8), cos(3 * pi / 8)
        float two[8]; // for 2, the odd ones
        t_waves() {
            constexpr double pi = std::numbers::pi;
            a = (float)cos(pi / 8.0), b = (float)cos(3.0 * pi / 8.0);
            for (int u = 0; u < 8; u++)
                at[u] = (float)(0.5 * (u ? 1.0 : sqrt(0.5)) * cos(u * pi / 16.0));
            two[1] = at[1] * (a + b) * 0.5f, two[7] = -at[7] * (a + b) * 0.5f;
            two[3] = at[3] * (b - a) * 0.5f, two[5] = -at[5] * (b - a) * 0.5f;
        }
    };
}
static const t_waves waves;

static unsigned char as_byte(float value) { return (unsigned char)(clamp(value, 0.f, 255.f) + 0.5f); }

static void averages_1(unsigned char* out, int, short* data) { *out = as_byte(data[0] * 0.125f + 128.f); }

static void averages_2(unsigned char* out, int next_row, short* data) {
    float rows[2][8];
    for (int x = 0; x < 8; x++) { // down, all columns side by side
        const float even = data[x] * waves.at[0], odd = data[8 + x] * waves.two[1] + data[24 + x] * waves.two[3] + data[40 + x] * waves.two[5] + data[56 + x] * waves.two[7];
        rows[0][x] = even + odd, rows[1][x] = even - odd;
    }
    for (const float* row : rows) {
        const float even = row[0] * waves.at[0] + 128.f, odd = row[1] * waves.two[1] + row[3] * waves.two[3] + row[5] * waves.two[5] + row[7] * waves.two[7];
        out[0] = as_byte(even + odd), out[1] = as_byte(even - odd);
        out += next_row;
    }
}

static void averages_4(unsigned char* out, int next_row, short* data) {
    constexpr float half = 0.70710678f; // cos(pi / 4)
    const auto four = [](const auto& f, float& a, float& b, float& c, float& d) {
        const float g0 = f(0) * waves.at[0], g1 = f(1) * waves.at[1] - f(7) * waves.at[7], g2 = (f(2) * waves.at[2] - f(6) * waves.at[6]) * half, g3 = f(3) * waves.at[3] - f(5) * waves.at[5];
        const float outer = g1 * waves.a + g3 * waves.b, inner = g1 * waves.b - g3 * waves.a;
        a = g0 + g2 + outer, b = g0 - g2 + inner, c = g0 - g2 - inner, d = g0 + g2 - outer;
    };
    float rows[4][8];
    for (int x = 0; x < 8; x++)
        four([&](int y) { return (float)data[y * 8 + x]; }, rows[0][x], rows[1][x], rows[2][x], rows[3][x]);
    for (const float* row : rows) {
        float to[4];
        four([&](int x) { return row[x]; }, to[0], to[1], to[2], to[3]);
        for (int x = 0; x < 4; x++)
            out[x] = as_byte(to[x] + 128.f);
        out += next_row;
    }
}

// makes something smaller: each value is the average of the area it's in place of. that's width x height of the large one's pixels, the
// last ones may only count in part. what has less than that, like the colors of a jpeg, is in between the two next to it
namespace {
    template<int channels, class t_sum> class t_averages {
    public:
        t_averages(double width, double height, int to_width, int to_height) : height(height), down((int)ceil(height)), to_height(to_height), same(width == to_width && height == to_height), sums((size_t)ceil(width) * channels), line(sums.size()), out((size_t)to_width * channels) {
            const int across = (int)ceil(width);
            for (int x = 0; x < to_width && !same; x++) {
                const t_from from = place(x, width, to_width, across);
                columns.push_back({ from.first, from.count });
                for (int i = 0; i < from.count; i++)
                    parts.push_back(from.part(i));
            }
        }
        template<class F> const float* row(int y, const F& from) { // from(n) are the values of the large one's row n
            if (same) {
                const auto* const values = from(y);
                for (size_t i = 0; i < out.size(); i++)
                    out[i] = (float)values[i];
                return out.data();
            }
            const t_from rows = place(y, height, to_height, down);
            const float one = rows.count > 16384 ? 64.f : 256.f; // what a row counts at most
            std::fill(sums.begin(), sums.end(), t_sum(0));
            int counted = 0;
            for (int i = 0; i < rows.count; i++) {
                const int part = larger((int)(rows.part(i) / rows.most * one + 0.5f), 1);
                add(from(rows.first + i), part);
                counted += part;
            }
            const float scale = 1.f / (float)counted;
            for (size_t i = 0; i < sums.size(); i++)
                line[i] = (float)sums[i] * scale;
            const float* part = parts.data();
            float* to = out.data();
            for (const t_columns& it : columns) {
                float all[channels] = {};
                const float* values = &line[(size_t)it.first * channels];
                for (int n = 0; n < it.count; n++, values += channels, part++)
                    for (int c = 0; c < channels; c++)
                        all[c] += values[c] * *part;
                for (int c = 0; c < channels; c++)
                    *to++ = all[c];
            }
            return out.data();
        }
    private:
        struct t_columns { int first, count; };
        struct t_from { // which ones count for one of the small ones, all together 1
            int first = 0, count = 1;
            float begin = 1.f, most = 1.f, end = 1.f; // the first, those in between and the last
            float part(int i) const { return i == 0 ? begin : i == count - 1 ? end : most; }
        };
        static t_from place(int i, double from, int to, int count) {
            t_from out;
            const double step = from / to;
            if (step < 1.0) {
                const double at = clamp((i + 0.5) * step - 0.5, 0.0, count - 1.0);
                out.first = (int)at;
                out.end = (float)(at - out.first);
                out.begin = 1.f - out.end;
                out.count = out.end > 0.f ? 2 : 1;
                return out;
            }
            const double begin = i * step, end = smaller((i + 1) * step, from);
            out.first = smaller((int)begin, count - 1);
            out.count = clamp((int)ceil(end), out.first + 1, count) - out.first;
            out.most = (float)(1.0 / step);
            out.begin = out.count > 1 ? (float)((out.first + 1 - begin) / step) : 1.f;
            out.end = (float)((end - (out.first + out.count - 1)) / step);
            return out;
        }
        template<class V> void add(const V* values, int part) {
            t_sum* const sum = sums.data();
            const size_t count = sums.size();
            for (size_t i = 0; i < count; i++)
                if constexpr (sizeof(V) == 1)
                    sum[i] += (uint16_t)(values[i] * part); // two bytes have room for it, they're quicker
                else
                    sum[i] += (t_sum)values[i] * (t_sum)part;
        }
        double height;
        int down, to_height;
        bool same;
        std::vector<t_columns> columns; // each one of the small ones
        std::vector<float> parts;       // what each of theirs counts
        std::vector<t_sum> sums;
        std::vector<float> line, out;
    };
}

// width x height are the way it's in the file. rgba stays empty when it's broken. false when it's for stb_image to do
static bool jpeg_in_parts(const unsigned char* file, size_t size, int width, int height, std::vector<unsigned char>& rgba) {
    stbi__context from;
    stbi__start_mem(&from, file, (int)size);
    const auto jpeg = std::make_unique<stbi__jpeg>();
    jpeg->s = &from;
    stbi__setup_jpeg(jpeg.get());
    struct t_done {
        stbi__jpeg* jpeg;
        ~t_done() { stbi__free_jpeg_components(jpeg, 4, 0); }
    } const done{ jpeg.get() };
    if (!stbi__decode_jpeg_header(jpeg.get(), STBI__SCAN_load))
        return true;
    if (from.img_n != 1 && from.img_n != 3) // 4 are for print
        return false;

    // the colors are often in fewer pixels than the brightness. none of them may get smaller than what's shown, and with half as many
    // again an average that starts between two of them is about right
    int parts = 8; // of a square of 8, across and down
    const auto across = [&](int i, int parts) { return (double)from.img_x * jpeg->img_comp[i].h / jpeg->img_h_max * parts / 8.0; };
    const auto down = [&](int i, int parts) { return (double)from.img_y * jpeg->img_comp[i].v / jpeg->img_v_max * parts / 8.0; };
    const auto enough = [&](int parts) {
        for (int i = 0; i < from.img_n; i++)
            if (across(i, parts) < width * 1.5 || down(i, parts) < height * 1.5)
                return false;
        return true;
    };
    while (parts > 1 && enough(parts / 2))
        parts /= 2;
    if (parts < 8)
        jpeg->idct_block_kernel = parts == 4 ? averages_4 : parts == 2 ? averages_2 : averages_1;

    int scans = 0;
    for (int part = stbi__get_marker(jpeg.get()); !stbi__EOI(part); part = stbi__get_marker(jpeg.get())) {
        if (stbi__SOS(part)) {
            // what's there of a file that's cut off is shown. of one that gets sharper with each scan only those with averages are needed for them
            if (++scans > most_scans || !stbi__process_scan_header(jpeg.get()))
                break;
            const bool needed = !jpeg->progressive || parts > 1 || !jpeg->spec_start;
            if (needed && !stbi__parse_entropy_coded_data(jpeg.get()))
                break;
            do {
                if (!needed || jpeg->marker == STBI__MARKER_none || STBI__RESTART(jpeg->marker))
                    jpeg->marker = stbi__skip_jpeg_junk_at_end(jpeg.get());
            } while (STBI__RESTART(jpeg->marker));
        }
        else if (stbi__DNL(part))
            stbi__skip(&from, 4);
        else if (!stbi__process_marker(jpeg.get(), part))
            break;
    }
    if (!scans)
        return true;
    if (jpeg->progressive)
        stbi__jpeg_finish(jpeg.get());

    std::vector<t_averages<1, int>> averages;
    std::vector<unsigned char> line;
    for (int i = 0; i < from.img_n; i++)
        averages.emplace_back(across(i, parts), down(i, parts), width, height);
    const auto row = [&](int i, int y) {
        const auto& all = jpeg->img_comp[i];
        return averages[i].row(y, [&](int y) {
            const unsigned char* const begin = all.data + (size_t)(y / parts * 8 + y % parts) * all.w2;
            if (parts == 8)
                return begin;
            line.resize((size_t)all.w2 / 8 * parts);
            for (int x = 0; x < all.w2 / 8; x++)
                for (int n = 0; n < parts; n++)
                    line[(size_t)x * parts + n] = begin[x * 8 + n];
            return (const unsigned char*)line.data();
        });
    };
    rgba.resize((size_t)width * height * 4);
    const bool is_rgb = jpeg->rgb == 3 || (jpeg->app14_color_transform == 0 && !jpeg->jfif);
    unsigned char* to = rgba.data();
    for (int y = 0; y < height; y++) {
        const float* const first = row(0, y);
        const float* const second = from.img_n == 3 ? row(1, y) : first, * const third = from.img_n == 3 ? row(2, y) : first;
        for (int x = 0; x < width; x++, to += 4) {
            if (from.img_n == 1 || is_rgb)
                to[0] = as_byte(first[x]), to[1] = as_byte(second[x]), to[2] = as_byte(third[x]);
            else {
                const float blue = second[x] - 128.f, red = third[x] - 128.f;
                to[0] = as_byte(first[x] + 1.402f * red), to[1] = as_byte(first[x] - 0.344136f * blue - 0.714136f * red), to[2] = as_byte(first[x] + 1.772f * blue);
            }
            to[3] = 255;
        }
    }
    return true;
}

// what can't be seen has a color as well, black mostly. at an edge it would be mixed in when the gpu draws it larger or smaller
static void color_hidden(std::vector<unsigned char>& rgba, int width, int height) {
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            unsigned char* const pixel = &rgba[((size_t)y * width + x) * 4];
            if (pixel[3])
                continue;
            int sums[3] = {}, count = 0;
            for (int v = larger(y - 1, 0); v <= smaller(y + 1, height - 1); v++)
                for (int u = larger(x - 1, 0); u <= smaller(x + 1, width - 1); u++)
                    if (const unsigned char* const other = &rgba[((size_t)v * width + u) * 4]; other[3]) {
                        for (int c = 0; c < 3; c++)
                            sums[c] += other[c];
                        count++;
                    }
            for (int c = 0; c < 3 && count; c++)
                pixel[c] = (unsigned char)(sums[c] / count);
        }
}

static std::vector<unsigned char> smaller_picture(const unsigned char* rgba, int width, int height, bool opaque, int to_width, int to_height) {
    if (width == to_width && height == to_height) {
        std::vector<unsigned char> same(rgba, rgba + (size_t)width * height * 4);
        if (!opaque)
            color_hidden(same, width, height);
        return same;
    }
    std::vector<unsigned char> out((size_t)to_width * to_height * 4);
    unsigned char* to = out.data();
    if (opaque) {
        t_averages<4, int> averages(width, height, to_width, to_height);
        for (int y = 0; y < to_height; y++) {
            const float* const row = averages.row(y, [&](int y) { return rgba + (size_t)y * width * 4; });
            for (int i = 0; i < to_width * 4; i++)
                *to++ = as_byte(row[i]);
        }
        return out;
    }
    t_averages<4, float> averages(width, height, to_width, to_height); // a pixel counts as much as can be seen of it
    std::vector<uint16_t> line((size_t)width * 4);
    for (int y = 0; y < to_height; y++) {
        const float* row = averages.row(y, [&](int y) {
            const unsigned char* const from = rgba + (size_t)y * width * 4;
            for (size_t i = 0; i < line.size(); i += 4) {
                for (int c = 0; c < 3; c++)
                    line[i + c] = (uint16_t)(from[i + c] * from[i + 3]);
                line[i + 3] = from[i + 3];
            }
            return line.data();
        });
        for (int x = 0; x < to_width; x++, row += 4, to += 4) {
            for (int c = 0; c < 3; c++)
                to[c] = row[3] > 0.f ? as_byte(row[c] / row[3]) : 0;
            to[3] = as_byte(row[3]);
        }
    }
    color_hidden(out, to_width, to_height);
    return out;
}

static void turn(std::vector<unsigned char>& rgba, int width, int height, int turned) { // width x height once it's the right way up
    if (turned == 1)
        return;
    const bool sideways = turned >= 5;
    const int row = sideways ? height : width, rows = sideways ? width : height; // the way it is
    std::vector<unsigned char> out(rgba.size());
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            int u = sideways ? y : x, v = sideways ? x : y;
            if (turned == 2 || turned == 3 || turned == 7 || turned == 8)
                u = row - 1 - u;
            if (turned == 3 || turned == 4 || turned == 6 || turned == 7)
                v = rows - 1 - v;
            memcpy(&out[((size_t)y * width + x) * 4], &rgba[((size_t)v * row + u) * 4], 4);
        }
    rgba = std::move(out);
}

t_pixels celosia::reading::pixels(const unsigned char* file, size_t size, const t_head& expected, int width, int height) {
    count++;
    t_pixels out;
    out.head = head(file, size);
    if (!out.head.width || out.head.width != expected.width || out.head.height != expected.height || out.head.turned != expected.turned)
        return out;
    width = clamp(width, 1, out.head.width), height = clamp(height, 1, out.head.height);
    const bool sideways = out.head.turned >= 5;
    const int to_width = sideways ? height : width, to_height = sideways ? width : height;
    static std::mutex one;
    std::unique_lock alone(one, std::defer_lock);
    const size_t all = (size_t)out.head.width * out.head.height;
    if (all > large)
        alone.lock();
    if (!is_jpeg(file, size) || !jpeg_in_parts(file, size, to_width, to_height, out.rgba)) {
        int from_width, from_height, channels;
        unsigned char* const rgba = all > most_pixels ? nullptr : stbi_load_from_memory(file, (int)size, &from_width, &from_height, &channels, 4);
        if (!rgba)
            return out;
        out.opaque = channels != 2 && channels != 4;
        out.rgba = smaller_picture(rgba, from_width, from_height, out.opaque, to_width, to_height);
        stbi_image_free(rgba);
    }
    if (!out.rgba.empty())
        turn(out.rgba, width, height, out.head.turned);
    return out;
}
