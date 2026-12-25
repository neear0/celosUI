#include "../ui.h"
#include "../system/paths.h"
#include <fstream>

// images::png(). each byte is written as the difference to the pixel above, which for a ui is mostly zeros, and what was there
// before is pointed back at (deflate with its fixed codes). a frame comes to a few percent of its size

namespace {
    struct t_bits {
        std::vector<unsigned char>& out;
        uint32_t held = 0;
        int count = 0;

        void add(uint32_t bits, int length) {
            held |= bits << count;
            for (count += length; count >= 8; count -= 8, held >>= 8)
                out.push_back((unsigned char)held);
        }
        void add_code(uint32_t code, int length) { // these start with their highest bit
            uint32_t turned = 0;
            for (int i = 0; i < length; i++)
                turned |= (code >> i & 1) << (length - 1 - i);
            add(turned, length);
        }
        void add_symbol(int symbol) {
            if (symbol < 144) add_code(0x30 + symbol, 8);
            else if (symbol < 256) add_code(0x190 + symbol - 144, 9);
            else if (symbol < 280) add_code(symbol - 256, 7);
            else add_code(0xC0 + symbol - 280, 8);
        }
        void add_copy(int length, int distance) { // 3 to 258 bytes, from up to 32768 before
            int code = 0;
            if (length == 258)
                add_symbol(285);
            else {
                const int l = length - 3;
                int extra = 0;
                while (l >> (extra + 3))
                    extra++;
                code = extra * 4 + (l >> extra); // four codes for every extra bit
                add_symbol(257 + code);
                add(l & ((1 << extra) - 1), extra);
            }
            const int d = distance - 1;
            int extra = 0;
            while (d >> (extra + 2))
                extra++;
            add_code(extra * 2 + (d >> extra), 5);
            add(d & ((1 << extra) - 1), extra);
        }
    };
}

static void deflate(std::vector<unsigned char>& out, const std::vector<unsigned char>& from) {
    t_bits bits{ out };
    bits.add(1, 1); // the last block
    bits.add(1, 2); // with the fixed codes
    std::vector<int> seen(1 << 15, -1); // where the same three bytes were last
    const int size = (int)from.size();
    for (int i = 0; i < size;) {
        int length = 0, distance = 0;
        if (i + 3 <= size) {
            const uint32_t three = from[i] | from[i + 1] << 8 | from[i + 2] << 16;
            int& last = seen[three * 2654435761u >> 17];
            if (last >= 0 && i - last <= 32768) {
                const int most = smaller(size - i, 258);
                while (length < most && from[last + length] == from[i + length])
                    length++;
                distance = i - last;
            }
            last = i;
        }
        if (length >= 3) {
            bits.add_copy(length, distance);
            i += length;
        }
        else
            bits.add_symbol(from[i++]);
    }
    bits.add_symbol(256); // the end
    bits.add(0, 7);
}

std::vector<unsigned char> celosia::resources::images::png(const std::vector<unsigned char>& rgba, int width, int height) {
    if (width <= 0 || height <= 0 || rgba.size() != (size_t)width * height * 4)
        return {};
    std::vector<unsigned char> out = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    const auto number = [](std::vector<unsigned char>& to, uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8)
            to.push_back((unsigned char)(v >> shift));
    };
    uint32_t sums[256];
    for (uint32_t i = 0; i < 256; i++) {
        sums[i] = i;
        for (int bit = 0; bit < 8; bit++)
            sums[i] = (sums[i] >> 1) ^ (0xEDB88320u & (0u - (sums[i] & 1)));
    }
    const auto chunk = [&](const char* type, const std::vector<unsigned char>& data) {
        number(out, (uint32_t)data.size());
        const size_t start = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), data.begin(), data.end());
        uint32_t sum = ~0u;
        for (size_t i = start; i < out.size(); i++)
            sum = (sum >> 8) ^ sums[(sum ^ out[i]) & 0xFF];
        number(out, ~sum);
    };

    std::vector<unsigned char> header;
    number(header, (uint32_t)width);
    number(header, (uint32_t)height);
    header.insert(header.end(), { 8, 6, 0, 0, 0 }); // 8 bits, rgba
    chunk("IHDR", header);

    const size_t row = (size_t)width * 4;
    std::vector<unsigned char> rows;
    rows.reserve((row + 1) * height);
    for (int y = 0; y < height; y++) {
        rows.push_back(2); // the difference to the row above
        for (size_t x = 0; x < row; x++)
            rows.push_back((unsigned char)(rgba[y * row + x] - (y ? rgba[(y - 1) * row + x] : 0)));
    }
    std::vector<unsigned char> data = { 0x78, 0x01 };
    deflate(data, rows);
    uint32_t a = 1, b = 0;
    for (const unsigned char byte : rows) {
        a = (a + byte) % 65521;
        b = (b + a) % 65521;
    }
    number(data, b << 16 | a);
    chunk("IDAT", data);
    chunk("IEND", {});
    return out;
}

bool celosia::resources::images::save(const std::string& path, const std::vector<unsigned char>& rgba, int width, int height) {
    const std::vector<unsigned char> bytes = png(rgba, width, height);
    if (bytes.empty())
        return false;
    std::ofstream file(path_of(path), std::ios::binary);
    file.write((const char*)bytes.data(), (std::streamsize)bytes.size());
    file.close();
    return !file.fail();
}
