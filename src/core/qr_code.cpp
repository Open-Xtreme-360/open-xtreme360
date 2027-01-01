// SPDX-License-Identifier: GPL-3.0-or-later
// ISO/IEC 18004, only what an address needs: bytes, versions 1 to 6, and the lowest error correction, as it's read from a
// clean screen.
#include "core/qr_code.h"

#include <algorithm>
#include <cstdlib>

namespace x360 {
namespace {

// Of each version: bytes of data and of correction in each block, and how many blocks.
struct Version {
	size_t data, correction, blocks;
};
constexpr Version VERSIONS[] = { { 19, 7, 1 }, { 34, 10, 1 }, { 55, 15, 1 }, { 80, 20, 1 }, { 108, 26, 1 }, { 68, 18, 2 } };
constexpr size_t CORRECTION_MAX = 26, ALL_MAX = 172;
// The lowest correction and the mask of (x + y) % 2, with what corrects them.
constexpr uint32_t FORMAT = 0b111011111000100;

uint8_t multiply(uint8_t a, uint8_t b)
{
	uint32_t product = 0;
	for (int bit = 7; bit >= 0; bit--)
		product = (product << 1 ^ (product >> 7) * 0x11D) ^ (b >> bit & 1) * a;
	return static_cast<uint8_t>(product);
}

struct Drawing {
	QrCode code;
	std::array<uint64_t, 41> taken = {};

	void put(int x, int y, bool dark)
	{
		if (x < 0 || y < 0 || x >= code.size || y >= code.size)
			return;
		const uint64_t bit = uint64_t{ 1 } << x;
		uint64_t &row = code.rows[static_cast<size_t>(y)];
		row = dark ? row | bit : row & ~bit;
		taken[static_cast<size_t>(y)] |= bit;
	}
	bool is_taken(int x, int y) const { return taken[static_cast<size_t>(y)] >> x & 1; }

	void frame()
	{
		const int end = code.size - 1;
		for (int i = 0; i <= end; i++) {
			put(i, 6, i % 2 == 0);
			put(6, i, i % 2 == 0);
		}
		for (const auto &[left, top] : { std::pair(3, 3), std::pair(end - 3, 3), std::pair(3, end - 3) }) {
			for (int y = -4; y <= 4; y++) {
				for (int x = -4; x <= 4; x++) {
					const int ring = std::max(std::abs(x), std::abs(y));
					put(left + x, top + y, ring != 2 && ring != 4);
				}
			}
		}
		if (code.size > 21) {
			for (int y = -2; y <= 2; y++) {
				for (int x = -2; x <= 2; x++)
					put(end - 6 + x, end - 6 + y, std::max(std::abs(x), std::abs(y)) != 1);
			}
		}
		for (int i = 0; i < 15; i++) {
			const bool dark = FORMAT >> i & 1;
			// Down the first corner's side and along its foot, and again shared by the other two.
			if (i < 8) {
				put(8, i < 6 ? i : i + 1, dark);
				put(end - i, 8, dark);
			} else {
				put(i == 8 ? 7 : 14 - i, 8, dark);
				put(8, end - 14 + i, dark);
			}
		}
		put(8, end - 7, true);
	}

	// Two columns at a time from the right, up and down in turn.
	void fill(const std::array<uint8_t, ALL_MAX> &bytes, size_t count)
	{
		size_t bit = 0;
		bool up = true;
		for (int right = code.size - 1; right > 0; right -= 2, up = !up) {
			if (right == 6)
				right--;
			for (int i = 0; i < code.size; i++) {
				const int y = up ? code.size - 1 - i : i;
				for (const int x : { right, right - 1 }) {
					if (is_taken(x, y))
						continue;
					const bool dark = bit < count * 8 && bytes[bit / 8] >> (7 - bit % 8) & 1;
					bit++;
					put(x, y, dark != ((x + y) % 2 == 0));
				}
			}
		}
	}
};

} // namespace

QrCode make_qr_code(std::string_view text)
{
	const auto fits = [&](const Version &one) { return text.size() + 2 <= one.data * one.blocks; };
	const Version *const version = std::find_if(std::begin(VERSIONS), std::end(VERSIONS), fits);
	if (version == std::end(VERSIONS))
		return {};

	// Four bits that say they're bytes, eight of how many, the bytes, and four that end it: half a byte off all along.
	const size_t room = version->data * version->blocks;
	std::array<uint8_t, ALL_MAX> data = {};
	auto add = [&, at = size_t{ 0 }](uint8_t byte) mutable {
		data[at] = static_cast<uint8_t>(data[at] | byte >> 4);
		data[++at] = static_cast<uint8_t>(byte << 4);
	};
	data[0] = 0x40;
	add(static_cast<uint8_t>(text.size()));
	for (const char c : text)
		add(static_cast<uint8_t>(c));
	for (size_t at = text.size() + 2, i = 0; at < room; at++, i++)
		data[at] = i % 2 ? 0x11 : 0xEC;

	std::array<uint8_t, CORRECTION_MAX> divisor = {};
	divisor[version->correction - 1] = 1;
	for (size_t i = 0, root = 1; i < version->correction; i++, root = multiply(static_cast<uint8_t>(root), 2)) {
		for (size_t j = 0; j < version->correction; j++)
			divisor[j] = static_cast<uint8_t>(multiply(divisor[j], static_cast<uint8_t>(root)) ^ (j + 1 < version->correction ? divisor[j + 1] : 0));
	}
	// The blocks' bytes take turns.
	std::array<uint8_t, ALL_MAX> all = {};
	for (size_t block = 0; block < version->blocks; block++) {
		std::array<uint8_t, CORRECTION_MAX + 1> rest = {};
		for (size_t i = 0; i < version->data; i++) {
			const uint8_t byte = data[block * version->data + i], factor = byte ^ rest[0];
			all[i * version->blocks + block] = byte;
			for (size_t j = 0; j < version->correction; j++)
				rest[j] = static_cast<uint8_t>((j + 1 < version->correction ? rest[j + 1] : 0) ^ multiply(divisor[j], factor));
		}
		for (size_t j = 0; j < version->correction; j++)
			all[room + j * version->blocks + block] = rest[j];
	}

	Drawing drawing;
	drawing.code.size = 21 + 4 * static_cast<int>(version - VERSIONS);
	drawing.frame();
	drawing.fill(all, room + version->correction * version->blocks);
	return drawing.code;
}

} // namespace x360
