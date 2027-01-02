// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/picture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>

#include "core/aurora_art.h"
#include "stb_image.h"

namespace x360 {
namespace {

constexpr int SIDE_MAX = 4096, PIXELS_MAX = 4'000'000; // 16 MB while it's read

struct Color {
	float r = 0, g = 0, b = 0, a = 0; // 0 to 255, multiplied by the alpha
};

struct Source {
	const uint8_t *pixels; // red, green, blue, alpha
	int width, height;

	void add(Color &to, int x, int y, float weight) const
	{
		const uint8_t *const p = pixels + 4 * (static_cast<size_t>(std::clamp(y, 0, height - 1)) * static_cast<size_t>(width)
			+ static_cast<size_t>(std::clamp(x, 0, width - 1)));
		const float alpha = p[3] * weight / 255;
		to.r += p[0] * alpha, to.g += p[1] * alpha, to.b += p[2] * alpha, to.a += p[3] * weight;
	}
	// The average of a rectangle, or between the four nearest pixels where it's smaller than one.
	Color sample(float left, float top, float right, float bottom) const
	{
		Color sum;
		if (right - left <= 1.5f && bottom - top <= 1.5f) {
			const float x = (left + right) / 2 - 0.5f, y = (top + bottom) / 2 - 0.5f, fx = x - std::floor(x), fy = y - std::floor(y);
			const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
			add(sum, ix, iy, (1 - fx) * (1 - fy));
			add(sum, ix + 1, iy, fx * (1 - fy));
			add(sum, ix, iy + 1, (1 - fx) * fy);
			add(sum, ix + 1, iy + 1, fx * fy);
			return sum;
		}
		const int x0 = static_cast<int>(left), x1 = std::max(x0 + 1, static_cast<int>(std::ceil(right)));
		const int y0 = static_cast<int>(top), y1 = std::max(y0 + 1, static_cast<int>(std::ceil(bottom)));
		const float weight = 1.0f / static_cast<float>((x1 - x0) * (y1 - y0));
		for (int y = y0; y < y1; y++) {
			for (int x = x0; x < x1; x++)
				add(sum, x, y, weight);
		}
		return sum;
	}
};

uint32_t pack(float r, float g, float b)
{
	const auto byte = [](float value) { return static_cast<uint32_t>(std::clamp(value + 0.5f, 0.0f, 255.0f)); };
	return 0xFF000000 | byte(r) << 16 | byte(g) << 8 | byte(b);
}

// Draws a part of the source over the image, stretched to the box.
void draw(Image &to, const Source &from, float left, float top, float width, float height, int x, int y, int w, int h)
{
	const float across = width / static_cast<float>(w), down = height / static_cast<float>(h);
	// As it is where nothing changes size, which is the store's wide pictures.
	if (across == 1 && down == 1 && left == std::floor(left) && top == std::floor(top)) {
		for (int row = 0; row < h; row++) {
			const uint8_t *p = from.pixels + 4 * (static_cast<size_t>(static_cast<int>(top) + row) * static_cast<size_t>(from.width) + static_cast<size_t>(left));
			uint32_t *out = &to.pixels[static_cast<size_t>(y + row) * static_cast<size_t>(to.width) + static_cast<size_t>(x)];
			for (int column = 0; column < w; column++, p += 4)
				*out++ = 0xFF000000 | static_cast<uint32_t>(p[0] * p[3] / 255) << 16 | static_cast<uint32_t>(p[1] * p[3] / 255) << 8 | static_cast<uint32_t>(p[2] * p[3] / 255);
		}
		return;
	}
	for (int row = 0; row < h; row++) {
		for (int column = 0; column < w; column++) {
			const float sx = left + static_cast<float>(column) * across, sy = top + static_cast<float>(row) * down;
			const Color c = from.sample(sx, sy, sx + across, sy + down);
			uint32_t &pixel = to.pixels[static_cast<size_t>(y + row) * static_cast<size_t>(to.width) + static_cast<size_t>(x + column)];
			const float rest = 1 - c.a / 255;
			pixel = pack(c.r + static_cast<float>(pixel >> 16 & 255) * rest, c.g + static_cast<float>(pixel >> 8 & 255) * rest,
				c.b + static_cast<float>(pixel & 255) * rest);
		}
	}
}

uint16_t to_565(const std::array<float, 3> &c)
{
	const auto part = [](float value, int most) { return static_cast<unsigned>(std::clamp(value * static_cast<float>(most) / 255 + 0.5f, 0.0f, static_cast<float>(most))); };
	return static_cast<uint16_t>(part(c[0], 31) << 11 | part(c[1], 63) << 5 | part(c[2], 31));
}

std::array<float, 3> from_565(uint16_t c)
{
	return { static_cast<float>(c >> 11) * 255 / 31, static_cast<float>(c >> 5 & 63) * 255 / 63, static_cast<float>(c & 31) * 255 / 31 };
}

// The two ends are the block's farthest colors along the line that fits them best.
void compress_block(const std::array<std::array<float, 3>, 16> &pixels, uint16_t *out)
{
	std::array<float, 3> mean = {}, axis = { 1, 1, 1 };
	for (const auto &p : pixels) {
		for (size_t c = 0; c < 3; c++)
			mean[c] += p[c] / 16;
	}
	float spread[3][3] = {};
	for (const auto &p : pixels) {
		for (size_t i = 0; i < 3; i++) {
			for (size_t j = 0; j < 3; j++)
				spread[i][j] += (p[i] - mean[i]) * (p[j] - mean[j]);
		}
	}
	for (int step = 0; step < 4; step++) {
		std::array<float, 3> next = {};
		for (size_t i = 0; i < 3; i++)
			next[i] = spread[i][0] * axis[0] + spread[i][1] * axis[1] + spread[i][2] * axis[2];
		const float length = std::max({ std::abs(next[0]), std::abs(next[1]), std::abs(next[2]) });
		if (length < 1e-3f)
			break;
		for (size_t i = 0; i < 3; i++)
			axis[i] = next[i] / length;
	}
	const float squared = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
	std::array<float, 16> along;
	for (size_t i = 0; i < 16; i++)
		along[i] = ((pixels[i][0] - mean[0]) * axis[0] + (pixels[i][1] - mean[1]) * axis[1] + (pixels[i][2] - mean[2]) * axis[2]) / squared;
	const auto [least, most] = std::minmax_element(along.begin(), along.end());
	const float inset = (*most - *least) / 32;
	const auto end = [&](float at) { return to_565({ mean[0] + axis[0] * at, mean[1] + axis[1] * at, mean[2] + axis[2] * at }); };
	uint16_t first = end(*most - inset), second = end(*least + inset);
	// Four colors rather than three needs the first to be the larger.
	if (first < second)
		std::swap(first, second);
	uint32_t choices = 0;
	if (first != second) {
		const auto a = from_565(first), b = from_565(second);
		const std::array<float, 3> line = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
		const float whole = line[0] * line[0] + line[1] * line[1] + line[2] * line[2];
		constexpr uint32_t CODES[] = { 0, 2, 3, 1 };
		for (size_t i = 0; i < 16; i++) {
			const float at = ((pixels[i][0] - a[0]) * line[0] + (pixels[i][1] - a[1]) * line[1] + (pixels[i][2] - a[2]) * line[2]) / whole;
			choices |= CODES[static_cast<size_t>(std::clamp(at * 3 + 0.5f, 0.0f, 3.0f))] << (2 * i);
		}
	}
	out[0] = first, out[1] = second;
	out[2] = static_cast<uint16_t>(choices), out[3] = static_cast<uint16_t>(choices >> 16);
}

struct Pixels {
	std::unique_ptr<uint8_t, void (*)(void *)> decoded = { nullptr, stbi_image_free };
	std::vector<uint8_t> unpacked; // in its place, if it came from Aurora
	int width = 0, height = 0;

	const uint8_t *data() const { return decoded ? decoded.get() : unpacked.empty() ? nullptr : unpacked.data(); }
};

Pixels decode(Bytes file, Art art)
{
	Pixels pixels;
	if (is_aurora_art(file)) {
		auto picture = read_aurora_art(file, art == Art::Cover ? AURORA_COVER : AURORA_BACKGROUND, PIXELS_MAX);
		if (picture && picture->width >= 8 && picture->height >= 8) {
			pixels.width = picture->width, pixels.height = picture->height;
			pixels.unpacked = std::move(picture->pixels);
		}
		return pixels;
	}
	int channels = 0;
	const int bytes = static_cast<int>(file.size());
	if (!stbi_info_from_memory(file.data(), bytes, &pixels.width, &pixels.height, &channels) || pixels.width < 8 || pixels.height < 8
		|| pixels.width > SIDE_MAX || pixels.height > SIDE_MAX || pixels.width * pixels.height > PIXELS_MAX)
		return {};
	pixels.decoded.reset(stbi_load_from_memory(file.data(), bytes, &pixels.width, &pixels.height, &channels, 4));
	return pixels;
}

Image blank(Art art)
{
	const ArtSize size = size_of(art);
	return { size.width, size.height, std::vector<uint32_t>(static_cast<size_t>(size.width) * static_cast<size_t>(size.height)) };
}

} // namespace

std::optional<Image> make_wide(Bytes file)
{
	const Pixels pixels = decode(file, Art::Wide);
	if (!pixels.data())
		return std::nullopt;
	Image image = blank(Art::Wide);
	const float shape = static_cast<float>(image.width) / static_cast<float>(image.height);
	const float width = static_cast<float>(pixels.width), height = static_cast<float>(pixels.height);
	const float w = std::min(width, height * shape), h = std::min(height, width / shape);
	draw(image, { pixels.data(), pixels.width, pixels.height }, (width - w) / 2, (height - h) / 2, w, h, 0, 0, image.width, image.height);
	return image;
}

std::optional<Image> make_square(Bytes file, int side)
{
	const Pixels pixels = decode(file, Art::Wide);
	if (!pixels.data())
		return std::nullopt;
	Image image = { side, side, std::vector<uint32_t>(static_cast<size_t>(side) * static_cast<size_t>(side)) };
	const float width = static_cast<float>(pixels.width), height = static_cast<float>(pixels.height), least = std::min(width, height);
	draw(image, { pixels.data(), pixels.width, pixels.height }, (width - least) / 2, (height - least) / 2, least, least, 0, 0, side, side);
	return image;
}

std::optional<Image> make_plain(Bytes file)
{
	const Pixels pixels = decode(file, Art::Wide);
	if (!pixels.data())
		return std::nullopt;
	const int width = pixels.width, height = pixels.height;
	Image image = { width, height, std::vector<uint32_t>(static_cast<size_t>(width) * static_cast<size_t>(height)) };
	draw(image, { pixels.data(), width, height }, 0, 0, static_cast<float>(width), static_cast<float>(height), 0, 0, width, height);
	return image;
}

std::optional<Image> make_cover(Bytes file)
{
	const Pixels pixels = decode(file, Art::Cover);
	if (!pixels.data())
		return std::nullopt;
	const int width = pixels.width, height = pixels.height;
	const Source source = { pixels.data(), width, height };
	Image cover = blank(Art::Cover);
	const int across = cover.width, down = cover.height;
	const float form = static_cast<float>(across) / static_cast<float>(down);
	const float shape = static_cast<float>(width) / static_cast<float>(height);
	const bool box = shape > 1.4f && shape < 1.56f;
	float left = 0, wide = static_cast<float>(width), tall = static_cast<float>(height);
	if (box) {
		// A box's back, spine and front, side by side.
		constexpr float FRONT = 0.47f;
		left = wide * (1 - FRONT);
		wide *= FRONT;
	}
	if (const float now = wide / tall; now > 0.6f && now < 0.9f) {
		const float w = std::min(wide, tall * form), h = std::min(tall, wide / form);
		draw(cover, source, left + (wide - w) / 2, (tall - h) / 2, w, h, 0, 0, across, down);
		return cover;
	}
	// Dark, so that the icon and any text over it stand out.
	Color mean = source.sample(0, 0, wide, tall);
	const float alpha = std::max(1.0f, mean.a) / 255, tone = 110 / std::max(110.0f, std::max({ mean.r, mean.g, mean.b }) / alpha) / alpha;
	for (int y = 0; y < down; y++) {
		const float light = tone * (1 - 0.55f * static_cast<float>(y) / static_cast<float>(down));
		std::fill_n(cover.pixels.begin() + static_cast<std::ptrdiff_t>(y) * across, across, pack(mean.r * light, mean.g * light, mean.b * light));
	}
	constexpr float ROOM = 288, ENLARGED = 3;
	const float scale = std::min(ENLARGED, ROOM / std::max(wide, tall));
	const int w = std::max(1, static_cast<int>(wide * scale)), h = std::max(1, static_cast<int>(tall * scale));
	draw(cover, source, left, 0, wide, tall, (across - w) / 2, (down - h) * 45 / 100, w, h);
	return cover;
}

std::vector<std::vector<uint16_t>> compress(const Image &image, int levels)
{
	std::vector<std::vector<uint16_t>> out;
	Image now = image;
	for (int level = 0; level < levels; level++) {
		if (level) {
			Image half = { now.width / 2, now.height / 2, {} };
			half.pixels.reserve(static_cast<size_t>(half.width) * static_cast<size_t>(half.height));
			for (int y = 0; y < half.height; y++) {
				for (int x = 0; x < half.width; x++) {
					const uint32_t *const p = &now.pixels[static_cast<size_t>(2 * y) * static_cast<size_t>(now.width) + static_cast<size_t>(2 * x)];
					const uint32_t four[] = { p[0], p[1], p[now.width], p[now.width + 1] };
					uint32_t mean = 0;
					for (int shift = 0; shift < 32; shift += 8) {
						uint32_t sum = 2;
						for (const uint32_t pixel : four)
							sum += pixel >> shift & 255;
						mean |= sum / 4 << shift;
					}
					half.pixels.push_back(mean);
				}
			}
			now = std::move(half);
		}
		std::vector<uint16_t> &blocks = out.emplace_back(static_cast<size_t>(now.width / 4) * static_cast<size_t>(now.height / 4) * 4);
		uint16_t *to = blocks.data();
		for (int y = 0; y + 4 <= now.height; y += 4) {
			for (int x = 0; x + 4 <= now.width; x += 4, to += 4) {
				std::array<std::array<float, 3>, 16> block;
				for (int i = 0; i < 16; i++) {
					const uint32_t p = now.pixels[static_cast<size_t>(y + i / 4) * static_cast<size_t>(now.width) + static_cast<size_t>(x + i % 4)];
					block[static_cast<size_t>(i)] = { static_cast<float>(p >> 16 & 255), static_cast<float>(p >> 8 & 255), static_cast<float>(p & 255) };
				}
				compress_block(block, to);
			}
		}
	}
	return out;
}

Image half_of(const Image &image)
{
	Image half{ image.width / 2, image.height / 2, {} };
	half.pixels.reserve(static_cast<size_t>(half.width) * static_cast<size_t>(half.height));
	for (int y = 0; y < half.height; y++) {
		for (int x = 0; x < half.width; x++) {
			uint32_t alpha = 0, colors[3] = {};
			for (const auto &[dx, dy] : { std::pair(0, 0), { 1, 0 }, { 0, 1 }, { 1, 1 } }) {
				const uint32_t pixel = image.pixels[static_cast<size_t>(2 * y + dy) * static_cast<size_t>(image.width) + static_cast<size_t>(2 * x + dx)];
				alpha += pixel >> 24;
				for (int i = 0; i < 3; i++)
					colors[i] += (pixel >> (8 * i) & 0xFF) * (pixel >> 24);
			}
			uint32_t all = (alpha + 2) / 4 << 24;
			for (int i = 0; alpha && i < 3; i++)
				all |= (colors[i] + alpha / 2) / alpha << (8 * i);
			half.pixels.push_back(all);
		}
	}
	return half;
}

Image blurred(const std::vector<std::vector<uint16_t>> &levels, Art art)
{
	constexpr int LEVEL = 2, WIDTH = 64, HEIGHT = 36, REACH = 2, TIMES = 3; // three even blurs are nearly a round one
	const ArtSize size = size_of(art);
	const int width = size.width >> LEVEL, height = size.height >> LEVEL;
	if (levels.size() <= LEVEL || levels[LEVEL].size() != static_cast<size_t>(width) * static_cast<size_t>(height) / 4)
		return {};
	std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
	const uint16_t *block = levels[LEVEL].data();
	for (int y = 0; y < height; y += 4) {
		for (int x = 0; x < width; x += 4, block += 4) {
			const auto a = from_565(block[0]), b = from_565(block[1]);
			for (int i = 0; i < 16; i++) {
				constexpr float OF_SECOND[] = { 0, 1, 1.0f / 3, 2.0f / 3 };
				const float second = OF_SECOND[block[2 + i / 8] >> (2 * (i % 8)) & 3];
				uint8_t *const p = &pixels[4 * (static_cast<size_t>(y + i / 4) * static_cast<size_t>(width) + static_cast<size_t>(x + i % 4))];
				for (size_t c = 0; c < 3; c++)
					p[c] = static_cast<uint8_t>(a[c] + (b[c] - a[c]) * second);
				p[3] = 255;
			}
		}
	}
	Image image = { WIDTH, HEIGHT, std::vector<uint32_t>(static_cast<size_t>(WIDTH) * HEIGHT) };
	// A cover's upper middle, where its picture is.
	const float across = static_cast<float>(width), down = std::min(static_cast<float>(height), across * HEIGHT / WIDTH);
	draw(image, { pixels.data(), width, height }, 0, (static_cast<float>(height) - down) * 0.5f, across, down, 0, 0, WIDTH, HEIGHT);
	// Along the rows and then the columns, with what's at an edge going on past it.
	const auto pass = [&](int count, int length, int next_line, int step) {
		std::vector<uint32_t> line(static_cast<size_t>(length));
		for (int i = 0; i < count; i++) {
			uint32_t *const first = &image.pixels[static_cast<size_t>(i * next_line)];
			for (int at = 0; at < length; at++)
				line[static_cast<size_t>(at)] = first[at * step];
			for (int at = 0; at < length; at++) {
				uint32_t red = 0, green = 0, blue = 0;
				for (int near = at - REACH; near <= at + REACH; near++) {
					const uint32_t pixel = line[static_cast<size_t>(std::clamp(near, 0, length - 1))];
					red += pixel >> 16 & 255, green += pixel >> 8 & 255, blue += pixel & 255;
				}
				constexpr uint32_t ALL = 2 * REACH + 1;
				first[at * step] = 0xFF000000 | (red + ALL / 2) / ALL << 16 | (green + ALL / 2) / ALL << 8 | (blue + ALL / 2) / ALL;
			}
		}
	};
	for (int i = 0; i < TIMES; i++) {
		pass(HEIGHT, WIDTH, WIDTH, 1);
		pass(WIDTH, HEIGHT, 1, WIDTH);
	}
	return image;
}

} // namespace x360
