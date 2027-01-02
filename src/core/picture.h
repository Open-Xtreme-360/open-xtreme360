// SPDX-License-Identifier: GPL-3.0-or-later
// The images of covers: read, cut to shape and packed as the console draws them.
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "core/bytes.h"

namespace x360 {

enum class Art { Cover, Wide }; // three by four, or sixteen by nine

// The size of the first level, which each of the others halves.
struct ArtSize {
	int width, height, levels;
};
constexpr ArtSize size_of(Art art) { return art == Art::Cover ? ArtSize{ 384, 512, 5 } : ArtSize{ 1280, 720, 3 }; }

struct Image {
	int width = 0, height = 0;
	std::vector<uint32_t> pixels; // 0xAARRGGBB
};

// Each reads a PNG, a JPEG or one of Aurora's .asset files.
// Cuts an image to sixteen by nine.
std::optional<Image> make_wide(Bytes file);
// An image as a cover: one that's nearly the shape is cut to fit, a whole box's wrap gives its front, and an icon
// goes on a background of its own color. Nothing if it can't be read or is unreasonably large.
std::optional<Image> make_cover(Bytes file);
// The middle of it, as a square.
std::optional<Image> make_square(Bytes file, int side);
// As it is.
std::optional<Image> make_plain(Bytes file);
// Half as wide and high, each pixel from four; the clear ones don't darken the edges.
Image half_of(const Image &image);
// DXT1's words, 4 for each block of 4 by 4 pixels, for the image and each half of it.
std::vector<std::vector<uint16_t>> compress(const Image &image, int levels);
// Made of compress()'s levels: a small blurred picture, sixteen by nine, to go behind a whole screen. Empty without them.
Image blurred(const std::vector<std::vector<uint16_t>> &levels, Art art);

} // namespace x360
