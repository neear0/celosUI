#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// writes a platform::capture() as a png, uncompressed
inline bool save_png(const std::string& path, const std::vector<unsigned char>& rgba, int width, int height) {
	if (rgba.size() != (size_t)width * height * 4)
		return false;
	std::vector<unsigned char> out = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
	const auto u32 = [](std::vector<unsigned char>& to, uint32_t v) {
		for (int shift = 24; shift >= 0; shift -= 8)
			to.push_back((unsigned char)(v >> shift));
	};
	const auto chunk = [&](const char* type, const std::vector<unsigned char>& data) {
		u32(out, (uint32_t)data.size());
		const size_t start = out.size();
		out.insert(out.end(), type, type + 4);
		out.insert(out.end(), data.begin(), data.end());
		uint32_t crc = ~0u;
		for (size_t i = start; i < out.size(); i++) {
			crc ^= out[i];
			for (int bit = 0; bit < 8; bit++)
				crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
		}
		u32(out, ~crc);
	};

	std::vector<unsigned char> header;
	u32(header, (uint32_t)width);
	u32(header, (uint32_t)height);
	header.insert(header.end(), { 8, 6, 0, 0, 0 }); // 8 bits, rgba
	chunk("IHDR", header);

	std::vector<unsigned char> rows; // each starts with its filter, none
	for (int y = 0; y < height; y++) {
		rows.push_back(0);
		const unsigned char* row = &rgba[(size_t)y * width * 4];
		rows.insert(rows.end(), row, row + (size_t)width * 4);
	}
	std::vector<unsigned char> data = { 0x78, 0x01 }; // zlib with stored blocks
	uint32_t a = 1, b = 0;
	for (size_t at = 0; at < rows.size(); at += 65535) {
		const size_t size = rows.size() - at < 65535 ? rows.size() - at : 65535;
		data.push_back(at + size == rows.size());
		data.insert(data.end(), { (unsigned char)size, (unsigned char)(size >> 8), (unsigned char)~size, (unsigned char)(~size >> 8) });
		data.insert(data.end(), rows.begin() + at, rows.begin() + at + size);
	}
	for (unsigned char byte : rows) {
		a = (a + byte) % 65521;
		b = (b + a) % 65521;
	}
	u32(data, b << 16 | a);
	chunk("IDAT", data);
	chunk("IEND", {});

	FILE* file = fopen(path.c_str(), "wb");
	if (!file)
		return false;
	const bool written = fwrite(out.data(), 1, out.size(), file) == out.size();
	return fclose(file) == 0 && written;
}
