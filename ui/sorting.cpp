#include "basics.h"
#include "sorting.h"
#include <algorithm>
#include <utility>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

using namespace celosia;

// what's left of a letter without its marks

static constexpr char latin[] = // from U+00C0 on, two for each
	"a a a a a a aec e e e e i i i i d n o o o o o . o u u u u y thss"
	"a a a a a a aec e e e e i i i i d n o o o o o . o u u u u y thy "
	"a a a a a a c c c c c c c c d d d d e e e e e e e e e e g g g g "
	"g g g g h h h h i i i i i i i i i i ijijj j k k k l l l l l l l "
	"l l l n n n n n n n n n o o o o o o oeoer r r r r r s s s s s s "
	"s s t t t t t t u u u u u u u u u u u u w w y y y z z z z z z s "
	". . . . . . . . . . . . . . . . . . . . . . . i . . l . . . . . "
	"o o . . . . . . . . . . . . . u u . . . . . . . . . . . . . . . "
	". . . . dzdzdzljljljnjnjnja a i i o o u u u u u u u u u u . a a "
	"a a aeae. . g g k k o o o o . . j dzdzdzg g . . n n a a aeae. . "
	"a a a a e e e e i i i i o o o o r r r r u u u u s s t t . . h h "
	". . . . . . a a e e o o o o o o o o y y ";
static constexpr char more_latin[] = // from U+1E00 on
	"aabbbbbbccddddddddddeeeeeeeeeeffgghhhhhhhhhhiiiikkkkkkllllllllmm"
	"mmmmnnnnnnnnoooooooopppprrrrrrrrssssssssssttttttttuuuuuuuuuuvvvv"
	"wwwwwwwwwwxxxxyyzzzzzzhtwyas..s.aaaaaaaaaaaaaaaaaaaaaaaaeeeeeeee"
	"eeeeeeeeiiiioooooooooooooooooooooooouuuuuuuuuuuuuuyyyyyyyy......";
static constexpr struct { unsigned int first, last; char16_t with[13]; } greek[] = { // small letters, for each a text would have
	{ 0x3AC, 0x3AF, u"\x3B1\x3B5\x3B7\x3B9" }, { 0x3CA, 0x3CE, u"\x3B9\x3C5\x3BF\x3C5\x3C9" }, { 0x390, 0x390, u"\x3B9" }, { 0x3B0, 0x3B0, u"\x3C5" }, { 0x3C2, 0x3C2, u"\x3C3" },
	{ 0x386, 0x38F, u"\x3B1\x387\x3B5\x3B7\x3B9\x38B\x3BF\x38D\x3C5\x3C9" }, { 0x3AA, 0x3AB, u"\x3B9\x3C5" }, { 0x451, 0x451, u"\x435" }, // the last one is cyrillic
};
static constexpr struct { unsigned int first, last; } marks[] = { { 0x300, 0x36F }, { 0x5B0, 0x5BD }, { 0x5BF, 0x5BF }, { 0x5C1, 0x5C2 }, { 0x64B, 0x65F }, { 0x670, 0x670 } }; // that come after their letter

static void add_plain_letter(std::string& to, unsigned int c) {
	if (const unsigned int i = c - 0xC0; c >= 0xC0 && i < (count(latin) - 1) / 2 && latin[i * 2] != '.')
		to.append(latin + i * 2, latin[i * 2 + 1] == ' ' ? 1 : 2);
	else if (c >= 0x1E00 && c < 0x1F00 && more_latin[c - 0x1E00] != '.')
		to.append(c == 0x1E9E ? 2 : 1, more_latin[c - 0x1E00]);
	else if (c >= 0xFF01 && c <= 0xFF5E) // as wide as a chinese one
		to += (char)small_letter(c - 0xFEE0);
	else if (std::none_of(std::begin(marks), std::end(marks), [&](const auto& those) { return c >= those.first && c <= those.last; })) {
		c = small_letter(c);
		for (const auto& row : greek)
			if (c >= row.first && c <= row.last) {
				c = row.with[c - row.first];
				break;
			}
		write_character(to, c);
	}
}

static uint64_t eight_small(uint64_t eight) { // eight letters below 0x80 at once
	const uint64_t from_a = eight + 0x3F3F3F3F3F3F3F3FULL, after_z = eight + 0x2525252525252525ULL;
	return eight | (from_a & ~after_z & 0x8080808080808080ULL) >> 2;
}

void celosia::add_plain(std::string& to, std::string_view text) {
	const char* at = text.data(), * const end = at + text.size();
	while (at < end) {
		const char* const from = at;
		const size_t before = to.size();
		uint64_t eight;
		while (end - at >= 8 && (memcpy(&eight, at, 8), (eight & 0x8080808080808080ULL) == 0))
			at += 8;
		while (at < end && (unsigned char)*at < 0x80)
			at++;
		to.append(from, at);
		size_t i = before;
		for (; i + 8 <= to.size(); i += 8) {
			memcpy(&eight, to.data() + i, 8);
			eight = eight_small(eight);
			memcpy(to.data() + i, &eight, 8);
		}
		for (; i < to.size(); i++)
			if (to[i] >= 'A' && to[i] <= 'Z')
				to[i] |= 0x20;
		if (at < end) {
			unsigned int c;
			at += read_character(&c, at, end);
			add_plain_letter(to, c);
		}
	}
}

// a number in a text goes by its value: a 0 for all of them, how many digits it has and then those

void celosia::add_sort_key(std::string& to, std::string_view text) {
	const auto digit = [](char c) { return c >= '0' && c <= '9'; };
	const size_t before = to.size();
	add_plain(to, text);
	size_t first = before;
	while (first < to.size() && !digit(to[first]))
		first++;
	if (first == to.size())
		return;
	thread_local std::string rest;
	rest.assign(to, first);
	to.resize(first);
	for (size_t i = 0; i < rest.size();) {
		if (!digit(rest[i])) {
			to += rest[i++];
			continue;
		}
		while (rest[i] == '0' && i + 1 < rest.size() && digit(rest[i + 1]))
			i++;
		size_t end = i;
		while (end < rest.size() && digit(rest[end]))
			end++;
		to += '0';
		to += (char)smaller(end - i, (size_t)255);
		to.append(rest, i, end - i);
		i = end;
	}
}

uint64_t celosia::sort_key(double number) {
	if (number != number)
		return no_sort_key;
	const uint64_t bits = std::bit_cast<uint64_t>(number + 0.0); // -0 is 0
	return bits >> 63 ? ~bits : bits | 1ULL << 63;
}
uint64_t celosia::sort_key(int64_t number) { return (uint64_t)number ^ 1ULL << 63; }

namespace {
	struct t_keyed {
		uint64_t key;
		int row;
	};
}

static void by_key(std::vector<t_keyed>& items, std::vector<t_keyed>& other, size_t from, size_t to) { // byte by byte from the last one, each pass leaves those with the same byte in order
	const size_t count = to - from;
	if (count < 256) {
		std::stable_sort(items.begin() + from, items.begin() + to, [](const t_keyed& a, const t_keyed& b) { return a.key < b.key; });
		return;
	}
	if (other.size() < items.size())
		other.resize(items.size());
	std::array<std::array<uint32_t, 256>, 8> counts{};
	for (size_t i = from; i < to; i++)
		for (int byte = 0; byte < 8; byte++)
			counts[byte][items[i].key >> (byte * 8) & 255]++;
	t_keyed* in = items.data() + from, * out = other.data() + from;
	for (int byte = 0; byte < 8; byte++) {
		std::array<uint32_t, 256>& places = counts[byte];
		if (places[in[0].key >> (byte * 8) & 255] == count) // it's the same in all of them
			continue;
		uint32_t next = 0;
		for (uint32_t& place : places)
			next += std::exchange(place, next);
		for (size_t i = 0; i < count; i++)
			out[places[in[i].key >> (byte * 8) & 255]++] = in[i];
		std::swap(in, out);
	}
	if (in != items.data() + from)
		memcpy(items.data() + from, in, count * sizeof(t_keyed));
}

t_in_order celosia::in_order(const std::vector<int>& rows, const std::vector<uint64_t>& keys) {
	std::vector<t_keyed> items, other;
	items.reserve(rows.size());
	t_in_order out;
	for (const int row : rows)
		if (keys[row] == no_sort_key)
			out.rows.push_back(row);
		else
			items.push_back({ keys[row], row });
	out.without = (int)out.rows.size();
	by_key(items, other, 0, items.size());
	out.like_last.resize(rows.size());
	std::vector<int> all(rows.size());
	for (size_t i = 0; i < items.size(); i++) {
		all[i] = items[i].row;
		out.like_last[i] = i > 0 && items[i].key == items[i - 1].key;
	}
	std::copy(out.rows.begin(), out.rows.end(), all.begin() + items.size());
	out.rows = std::move(all);
	return out;
}

static uint64_t eight_at(const t_many_texts& keys, int row, size_t depth) { // the first of them counts the most, 0 after its end
	const size_t from = keys.begin_of(row) + depth, end = keys.ends[row];
	if (from >= end)
		return 0;
	uint64_t eight = 0;
	if (from + 8 <= keys.all.size())
		memcpy(&eight, keys.all.data() + from, 8);
	else
		memcpy(&eight, keys.all.data() + from, end - from);
	eight = (eight & 0x00FF00FF00FF00FFULL) << 8 | (eight >> 8 & 0x00FF00FF00FF00FFULL);
	eight = (eight & 0x0000FFFF0000FFFFULL) << 16 | (eight >> 16 & 0x0000FFFF0000FFFFULL);
	eight = eight << 32 | eight >> 32;
	return end - from < 8 ? eight & ~0ULL << (8 - (end - from)) * 8 : eight;
}

t_in_order celosia::in_order(const std::vector<int>& rows, const t_many_texts& keys) { // eight bytes at a time, then those that had the same ones by the next eight
	std::vector<t_keyed> items, other;
	items.reserve(rows.size());
	t_in_order out;
	for (const int row : rows)
		if (keys.ends[row] == keys.begin_of(row))
			out.rows.push_back(row);
		else
			items.push_back({ 0, row });
	out.without = (int)out.rows.size();
	out.like_last.assign(rows.size(), true);
	if (!items.empty())
		out.like_last[0] = false;
	struct t_run { size_t from, to, depth; };
	std::vector<t_run> left = { { 0, items.size(), 0 } };
	while (!left.empty()) {
		const t_run run = left.back();
		left.pop_back();
		if (run.to - run.from < 2)
			continue;
		if (run.to - run.from < 24) {
			const auto rest = [&](const t_keyed& item) { return keys[item.row].substr(run.depth); };
			std::stable_sort(items.begin() + run.from, items.begin() + run.to, [&](const t_keyed& a, const t_keyed& b) { return rest(a) < rest(b); });
			for (size_t i = run.from + 1; i < run.to; i++)
				out.like_last[i] = rest(items[i]) == rest(items[i - 1]);
			continue;
		}
		bool same = true;
		for (size_t i = run.from; i < run.to; i++) {
			items[i].key = eight_at(keys, items[i].row, run.depth);
			same &= items[i].key == items[run.from].key;
		}
		if (!same)
			by_key(items, other, run.from, run.to);
		for (size_t i = run.from, next; i < run.to; i = next) {
			next = i + 1;
			while (next < run.to && items[next].key == items[i].key)
				next++;
			if (i > run.from)
				out.like_last[i] = false;
			if ((items[i].key & 255) != 0) // otherwise that was all of them
				left.push_back({ i, next, run.depth + 8 });
		}
	}
	std::vector<int> all(rows.size());
	for (size_t i = 0; i < items.size(); i++)
		all[i] = items[i].row;
	std::copy(out.rows.begin(), out.rows.end(), all.begin() + items.size());
	out.rows = std::move(all);
	return out;
}

void t_in_order::turn_around() {
	const size_t count = rows.size() - without;
	std::vector<int> turned(rows.size());
	std::vector<char> like(rows.size());
	size_t to = 0;
	for (size_t end = count, from; end > 0; end = from) {
		from = end - 1;
		while (from > 0 && like_last[from])
			from--;
		for (size_t i = from; i < end; i++, to++) {
			turned[to] = rows[i];
			like[to] = i > from;
		}
	}
	std::copy(rows.begin() + count, rows.end(), turned.begin() + count);
	std::copy(like_last.begin() + count, like_last.end(), like.begin() + count);
	rows = std::move(turned);
	like_last = std::move(like);
}

std::vector<std::string> celosia::plain_words(std::string_view text) {
	std::vector<std::string> words;
	for (size_t i = 0; i < text.size();) {
		const size_t end = smaller(text.find_first_of(" \t\n", i), text.size());
		std::string word;
		add_plain(word, text.substr(i, end - i));
		if (!word.empty())
			words.push_back(std::move(word));
		i = end + 1;
	}
	std::stable_sort(words.begin(), words.end(), [](const std::string& a, const std::string& b) { return a.size() > b.size(); }); // the longest is in the fewest
	return words;
}

static const char* find_word(const char* at, const char* const end, const std::string& word) { // end when it isn't there
	const size_t more = word.size() - 1;
#if defined(__SSE2__) || defined(_M_X64)
	const __m128i first = _mm_set1_epi8(word.front()), last = _mm_set1_epi8(word.back());
	for (; end - at >= (ptrdiff_t)(more + 16); at += 16) { // where its first and its last letter are that far from each other
		const __m128i firsts = _mm_cmpeq_epi8(first, _mm_loadu_si128((const __m128i*)at)), lasts = _mm_cmpeq_epi8(last, _mm_loadu_si128((const __m128i*)(at + more)));
		for (unsigned int found = (unsigned int)_mm_movemask_epi8(_mm_and_si128(firsts, lasts)); found != 0; found &= found - 1)
			if (const char* const here = at + std::countr_zero(found); memcmp(here, word.data(), word.size()) == 0)
				return here;
	}
#endif
	while (end - at > (ptrdiff_t)more) {
		at = (const char*)memchr(at, word.front(), end - at - more);
		if (!at)
			break;
		if (memcmp(at, word.data(), word.size()) == 0)
			return at;
		at++;
	}
	return end;
}

bool celosia::has_words(std::string_view plain, const std::vector<std::string>& words) {
	const char* const end = plain.data() + plain.size();
	return std::all_of(words.begin(), words.end(), [&](const std::string& word) { return find_word(plain.data(), end, word) != end; });
}

std::vector<char> celosia::which_have(const t_many_texts& plain, const std::vector<std::string>& words) {
	std::vector<char> out(plain.count(), words.empty());
	if (words.empty())
		return out;
	const char* const begin = plain.all.data(), * const end = begin + plain.all.size();
	const std::vector<std::string> others(words.begin() + 1, words.end());
	int row = 0;
	for (const char* at = begin; (at = find_word(at, end, words[0])) != end;) { // through all of them at once, most rows aren't looked at on their own
		const size_t from = at - begin;
		while (plain.ends[row] <= from)
			row++;
		if (from + words[0].size() > plain.ends[row]) { // it goes on into the next one
			at++;
			continue;
		}
		out[row] = has_words(plain[row], others);
		at = begin + plain.ends[row];
	}
	return out;
}
