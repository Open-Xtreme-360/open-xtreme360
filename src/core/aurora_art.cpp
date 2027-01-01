// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/aurora_art.h"

#include <algorithm>
#include <array>

namespace x360 {
namespace {

constexpr uint32_t MAGIC = 0x52584541; // RXEA
constexpr size_t PLACES = 25, FIRST_PLACE = 20, PLACE_BYTES = 64, HEADER_BYTES = 2048;
constexpr size_t TEXTURE = 40; // the GPU's description of it, from the start of its place
constexpr uint32_t TILED = 1u << 31, DXT5_IN_WORDS = 20 | 1 << 6;
constexpr size_t BLOCK_BYTES = 16;

using Color = std::array<uint8_t, 4>;

std::array<Color, 4> colors_of(uint16_t first, uint16_t second)
{
	const auto color = [](unsigned c) {
		return std::array<unsigned, 3>{ (c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31 };
	};
	const auto a = color(first), b = color(second);
	std::array<Color, 4> colors = {};
	for (size_t i = 0; i < 3; i++) {
		colors[0][i] = static_cast<uint8_t>(a[i]);
		colors[1][i] = static_cast<uint8_t>(b[i]);
		colors[2][i] = static_cast<uint8_t>((2 * a[i] + b[i]) / 3);
		colors[3][i] = static_cast<uint8_t>((a[i] + 2 * b[i]) / 3);
	}
	return colors;
}

std::array<uint8_t, 8> alphas_of(unsigned a, unsigned b)
{
	std::array<uint8_t, 8> alphas = { static_cast<uint8_t>(a), static_cast<uint8_t>(b), 0, 0, 0, 0, 0, 255 };
	const unsigned steps = a > b ? 7 : 5;
	for (unsigned i = 1; i < steps; i++)
		alphas[i + 1] = static_cast<uint8_t>(((steps - i) * a + i * b) / steps);
	return alphas;
}

} // namespace

bool is_aurora_art(Bytes file) { return has(file, 0, HEADER_BYTES) && be32(file, 0) == MAGIC; }

std::optional<AuroraPicture> read_aurora_art(Bytes file, size_t place, int pixels_max)
{
	if (!is_aurora_art(file) || place >= PLACES)
		return std::nullopt;
	const size_t at = FIRST_PLACE + place * PLACE_BYTES, offset = be32(file, at), bytes = be32(file, at + 4);
	const Bytes data = file.subspan(HEADER_BYTES);
	if (!bytes || !has(data, offset, bytes))
		return std::nullopt;
	const uint32_t layout = be32(file, at + TEXTURE), format = be32(file, at + TEXTURE + 4), size = be32(file, at + TEXTURE + 8);
	const size_t width = (size & 8191) + 1, height = (size >> 13 & 8191) + 1;
	const size_t across = (width + 3) / 4, down = (height + 3) / 4, pitch = (layout >> 22 & 511) * 8; // in blocks of 4 by 4
	if (layout & TILED || (format & 255) != DXT5_IN_WORDS || pitch < across || width * height > static_cast<size_t>(pixels_max)
		|| ((down - 1) * pitch + across) * BLOCK_BYTES > bytes)
		return std::nullopt;
	AuroraPicture picture = { static_cast<int>(width), static_cast<int>(height), std::vector<uint8_t>(width * height * 4) };
	for (size_t row = 0; row < down; row++) {
		for (size_t column = 0; column < across; column++) {
			const size_t block = offset + (row * pitch + column) * BLOCK_BYTES;
			const auto word = [&](size_t i) { return be16(data, block + 2 * i); };
			const auto alphas = alphas_of(word(0) & 255, word(0) >> 8);
			const auto colors = colors_of(word(4), word(5));
			uint64_t alpha_codes = word(1) | static_cast<uint64_t>(word(2)) << 16 | static_cast<uint64_t>(word(3)) << 32;
			uint32_t color_codes = word(6) | static_cast<uint32_t>(word(7)) << 16;
			for (size_t i = 0; i < 16; i++, alpha_codes >>= 3, color_codes >>= 2) {
				const size_t x = column * 4 + i % 4, y = row * 4 + i / 4;
				if (x >= width || y >= height)
					continue;
				Color color = colors[color_codes & 3];
				color[3] = alphas[alpha_codes & 7];
				std::copy(color.begin(), color.end(), picture.pixels.begin() + static_cast<std::ptrdiff_t>((y * width + x) * 4));
			}
		}
	}
	return picture;
}

} // namespace x360
