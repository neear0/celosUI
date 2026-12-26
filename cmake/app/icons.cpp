#include <ui/ui.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <ui/system/paths.h>

// celosui_app() runs this while an app is built: its icon in every size the system wants, each made out of the whole picture. what windows
// and linux make of a large one by themselves is blurry
//   celosui_icons <icon.png> <app.ico or a folder> <size>...

using namespace celosia;

static void add(std::vector<unsigned char>& out, unsigned int number, int bytes) { // the lowest first
    for (int i = 0; i < bytes; i++)
        out.push_back((unsigned char)(number >> i * 8));
}

static std::vector<unsigned char> as_bitmap(const platform::t_icon& icon) { // from the bottom up, and a mask that nobody looks at when there's an alpha
    std::vector<unsigned char> out;
    const int mask_row = (icon.width + 31) / 32 * 4;
    for (const int number : { 40, icon.width, icon.height * 2 })
        add(out, (unsigned int)number, 4);
    add(out, 1, 2);
    add(out, 32, 2);
    out.resize(40);
    for (int y = icon.height - 1; y >= 0; y--)
        for (int x = 0; x < icon.width; x++) {
            const unsigned char* const pixel = &icon.rgba[((size_t)y * icon.width + x) * 4];
            out.insert(out.end(), { pixel[2], pixel[1], pixel[0], pixel[3] });
        }
    for (int y = icon.height - 1; y >= 0; y--)
        for (int byte = 0; byte < mask_row; byte++) {
            unsigned char bits = 0;
            for (int x = byte * 8; x < smaller(byte * 8 + 8, icon.width); x++)
                bits |= icon.rgba[((size_t)y * icon.width + x) * 4 + 3] == 0 ? 0x80 >> x % 8 : 0;
            out.push_back(bits);
        }
    return out;
}

static std::vector<unsigned char> as_png(const platform::t_icon& icon) { return resources::images::png(icon.rgba, icon.width, icon.height); }

static std::vector<unsigned char> as_ico(const std::vector<platform::t_icon>& icons) {
    std::vector<unsigned char> out, pictures;
    add(out, 0, 2);
    add(out, 1, 2);
    add(out, (unsigned int)icons.size(), 2);
    for (const platform::t_icon& icon : icons) {
        const std::vector<unsigned char> picture = icon.width > 48 ? as_png(icon) : as_bitmap(icon); // small ones aren't pngs anywhere, not every program expects that
        out.push_back((unsigned char)icon.width); // 256 is 0
        out.push_back((unsigned char)icon.height);
        add(out, 0, 2);
        add(out, 1, 2);
        add(out, 32, 2);
        add(out, (unsigned int)picture.size(), 4);
        add(out, (unsigned int)(6 + icons.size() * 16 + pictures.size()), 4);
        pictures.insert(pictures.end(), picture.begin(), picture.end());
    }
    out.insert(out.end(), pictures.begin(), pictures.end());
    return out;
}

static bool write(const std::filesystem::path& path, const std::vector<unsigned char>& bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write((const char*)bytes.data(), (std::streamsize)bytes.size());
    return (bool)file.flush();
}

int main(int argc, char** argv) {
    std::string png;
    if (argc < 4 || !read_file(argv[1], &png)) {
        fprintf(stderr, "celosui_icons <icon.png> <app.ico or a folder> <size>...\n");
        return 1;
    }
    const platform::t_icon icon((const unsigned char*)png.data(), (int)png.size());
    if (icon.rgba.empty()) {
        fprintf(stderr, "%s isn't a png\n", argv[1]);
        return 1;
    }
    const std::filesystem::path to = path_of(argv[2]);
    std::vector<platform::t_icon> icons;
    for (int i = 3; i < argc; i++)
        icons.push_back(icon.sized(atoi(argv[i])));
    bool written = true;
    if (to.extension() == ".ico")
        written = write(to, as_ico(icons));
    else
        for (int i = 3; i < argc; i++)
            written = write(to / (std::string(argv[i]) + ".png"), as_png(icons[i - 3])) && written;
    if (!written)
        fprintf(stderr, "%s can't be written\n", argv[2]);
    return written ? 0 : 1;
}
