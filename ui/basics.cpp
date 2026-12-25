#include "ui.h"

void celosia::to_hsv(float r, float g, float b, float& h, float& s, float& v) { // foley and van dam's, with the three channels put in order first
	float offset = 0.f;
	if (g < b) {
		std::swap(g, b);
		offset = -1.f;
	}
	if (r < g) {
		std::swap(r, g);
		offset = -2.f / 6.f - offset;
	}
	const float chroma = r - (g < b ? g : b);
	h = fabsf(offset + (g - b) / (6.f * chroma + 1e-20f));
	s = chroma / (r + 1e-20f);
	v = r;
}

void celosia::from_hsv(float h, float s, float v, float& r, float& g, float& b) {
	if (s == 0.f) {
		r = g = b = v;
		return;
	}
	h = fmodf(h, 1.f) / (60.f / 360.f);
	const int sixth = std::isnan(h) ? 0 : (int)h;
	const float along = h - (float)sixth;
	const float low = v * (1.f - s), falling = v * (1.f - s * along), rising = v * (1.f - s * (1.f - along));
	switch (sixth) {
	case 0: r = v; g = rising; b = low; break;
	case 1: r = falling; g = v; b = low; break;
	case 2: r = low; g = v; b = rising; break;
	case 3: r = low; g = falling; b = v; break;
	case 4: r = rising; g = low; b = v; break;
	default: r = v; g = low; b = falling; break;
	}
}

// fnv-1a in 64 bits, and murmur's last step so that ids next to each other end up far apart
static constexpr uint64_t hash_prime = 0x100000001B3u, hash_start = 0xCBF29CE484222325u;
static celosia::t_id finish(uint64_t state) {
	celosia::t_id h = (celosia::t_id)(state ^ state >> 32);
	h = (h ^ h >> 16) * 0x85EBCA6Bu;
	h = (h ^ h >> 13) * 0xC2B2AE35u;
	h ^= h >> 16;
	return h ? h : 1u; // 0 is for no item
}

template<class T> static celosia::t_id hash_text(const char* c, celosia::t_id seed, const T& is_end) {
	const uint64_t start = (hash_start ^ seed) * hash_prime;
	uint64_t h = start;
	for (; !is_end(c); c++) {
		if (*c == '#' && !is_end(c + 1) && c[1] == '#' && !is_end(c + 2) && c[2] == '#')
			h = start;
		h = (h ^ (unsigned char)*c) * hash_prime;
	}
	return finish(h);
}
celosia::t_id celosia::hash(std::string_view text, t_id seed) { return hash_text(text.data(), seed, [end = text.data() + text.size()](const char* c) { return c == end; }); }
celosia::t_id celosia::hash(const char* text, t_id seed) { return hash_text(text, seed, [](const char* c) { return !*c; }); }

celosia::t_id celosia::hash_number(uint32_t number, t_id seed) { return finish(((uint64_t)seed << 32 | number) * 0x9E3779B97F4A7C15u); }

celosia::t_id celosia::hash_bytes(const void* data, size_t size, t_id seed) {
	uint64_t h = (hash_start ^ seed) * hash_prime;
	for (size_t i = 0; i < size; i++)
		h = (h ^ ((const unsigned char*)data)[i]) * hash_prime;
	return finish(h);
}

int celosia::read_character(unsigned int* c, const char* text, const char* end) {
	const auto byte = [&](int i) { return text + i < end ? (unsigned int)(unsigned char)text[i] : 0u; }; // 0 past the end, which ends a character too
	const unsigned int first = byte(0);
	if (first < 0x80) {
		*c = first;
		return 1;
	}
	*c = no_character;
	const int length = first >= 0xF8 || first < 0xC0 ? 0 : first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : 2;
	if (length == 0)
		return 1;
	unsigned int value = first & (0x7Fu >> length), there = 1;
	bool valid = true;
	for (int i = 1; i < length; i++) {
		there += byte(i) != 0;
		valid = valid && (byte(i) & 0xC0) == 0x80;
		value = value << 6 | (byte(i) & 0x3F);
	}
	const unsigned int least = length == 2 ? 0x80 : length == 3 ? 0x800 : 0x10000; // it would have fit into fewer bytes otherwise
	if (!valid || value < least || value > last_character || (value >= 0xD800 && value < 0xE000))
		return (int)there;
	*c = value;
	return length;
}
