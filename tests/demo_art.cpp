// SPDX-License-Identifier: GPL-3.0-or-later
#include "demo_art.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "imgui_internal.h"

#include "core/picture.h"

namespace x360 {
namespace {

constexpr int WIDTH = 224, HEIGHT = 300; // 3:4, sharp up to a cover of the large size at 1080p

struct Point {
	float x, y;
};
constexpr Point MOUNTAINS[] = { { 0, 120 }, { 40, 84 }, { 74, 116 }, { 110, 70 }, { 150, 118 } };
constexpr Point CITY[] = { { 0, 130 }, { 26, 130 }, { 26, 92 }, { 52, 92 }, { 52, 112 }, { 80, 112 }, { 80, 66 }, { 104, 66 },
	{ 104, 104 }, { 128, 104 }, { 128, 88 }, { 150, 88 } };
constexpr Point TOWER[] = { { 0, 200 }, { 44, 200 }, { 64, 86 }, { 75, 56 }, { 86, 86 }, { 106, 200 }, { 150, 200 } };

enum Shape { Mountains, City, Waves, Tower };

constexpr struct {
	uint32_t sky, sun, land, ground;
	Shape shape;
	float x, y, r;
} COVERS[] = {
	{ 0xE58A4E, 0xFFD9A0, 0xA8483F, 0x2A1528, Mountains, 104, 58, 24 }, { 0x2B2466, 0xFF6FA5, 0x4A3FA8, 0x120E33, City, 76, 62, 30 },
	{ 0x7CC6D6, 0xFFF2C9, 0x2D7F9C, 0x0F3A52, Waves, 42, 50, 18 }, { 0x1B1F3B, 0xF0C36A, 0xC9D2EA, 0x0B0D1F, Tower, 112, 48, 26 },
	{ 0xC9B48A, 0xF7EAD0, 0x7A6242, 0x33281B, City, 38, 44, 16 }, { 0xF2B5A0, 0xFFFFFF, 0xD3574B, 0x4B1F2B, Waves, 108, 54, 22 },
	{ 0xA9CFA3, 0xF4F7D7, 0x3F7A53, 0x163325, Mountains, 48, 46, 20 }, { 0x8C3B3B, 0xFFCF9F, 0x4D1F2C, 0x1D0C14, Tower, 40, 60, 22 },
	{ 0xF0CF7A, 0xFFF6DF, 0xC98A3A, 0x5B3517, Waves, 110, 46, 20 }, { 0xBCDCF2, 0xFFFFFF, 0x6FA3CF, 0x23486E, Mountains, 40, 52, 18 },
	{ 0x46546B, 0xFFD57E, 0x232C3C, 0x10151F, City, 116, 40, 14 }, { 0x20403F, 0x8FF0CF, 0x3C7A72, 0x0C1F1F, Tower, 108, 60, 28 },
	{ 0x4F7FD0, 0xDCECFF, 0x264A94, 0x0F2250, Mountains, 106, 44, 18 }, { 0xFF8A5C, 0xFFE0A3, 0xB8322F, 0x3D0F18, Waves, 44, 58, 26 },
};

template <size_t N> float line(const Point (&points)[N], float x)
{
	size_t i = 1;
	while (i + 1 < N && points[i].x <= x)
		i++;
	const Point a = points[i - 1], b = points[i];
	return b.x == a.x ? b.y : a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
}

float land_at(Shape shape, float x)
{
	switch (shape) {
	case Mountains: return line(MOUNTAINS, x);
	case City: return line(CITY, x);
	case Tower: return line(TOWER, x);
	case Waves: break;
	}
	return 118 + 12 * std::sin(x * 0.075f + 2.6f);
}

struct Color {
	float r, g, b;
	void mix(uint32_t with, float share)
	{
		share = std::clamp(share, 0.0f, 1.0f);
		r += (static_cast<float>(with >> 16 & 0xFF) - r) * share;
		g += (static_cast<float>(with >> 8 & 0xFF) - g) * share;
		b += (static_cast<float>(with & 0xFF) - b) * share;
	}
};

ImTextureData *textures[std::size(COVERS)];

ImTextureData *draw(size_t index)
{
	const auto &cover = COVERS[index];
	ImTextureData *const texture = IM_NEW(ImTextureData)();
	texture->Create(ImTextureFormat_RGBA32, WIDTH, HEIGHT);
	constexpr float UNIT = 150.0f / WIDTH;
	for (int px = 0; px < WIDTH; px++) {
		const float x = (static_cast<float>(px) + 0.5f) * UNIT;
		// Across the pixel too, as a steep edge is soft only that way.
		constexpr int ACROSS = 4;
		float land[ACROSS];
		for (int i = 0; i < ACROSS; i++)
			land[i] = land_at(cover.shape, x + ((static_cast<float>(i) + 0.5f) / ACROSS - 0.5f) * UNIT);
		const float ground = 162 + 8 * std::sin(x * 0.055f + 3.4f);
		for (int py = 0; py < HEIGHT; py++) {
			const float y = (static_cast<float>(py) + 0.5f) * UNIT;
			Color color = {};
			color.mix(cover.sky, 1);
			color.mix(cover.sun, (cover.r - std::hypot(x - cover.x, y - cover.y)) / UNIT + 0.5f);
			float share = 0;
			for (const float edge : land)
				share += std::clamp((y - edge) / UNIT + 0.5f, 0.0f, 1.0f) / ACROSS;
			color.mix(cover.land, share);
			color.mix(cover.ground, (y - ground) / UNIT + 0.5f);
			const ImU32 value = IM_COL32(static_cast<int>(color.r), static_cast<int>(color.g), static_cast<int>(color.b), 255);
			*reinterpret_cast<ImU32 *>(texture->GetPixelsAt(px, py)) = value;
		}
	}
	texture->SetStatus(ImTextureStatus_WantCreate);
	ImGui::RegisterUserTexture(texture);
	return texture;
}

} // namespace

ImTextureRef drawn_cover(uint32_t seed)
{
	const size_t index = (seed * 0x9E3779B1u >> 16) % std::size(COVERS);
	if (!textures[index])
		textures[index] = draw(index);
	return textures[index]->GetTexRef();
}

ImTextureRef blurred_cover(uint32_t seed)
{
	static ImTextureData *all[std::size(COVERS)];
	const size_t index = (seed * 0x9E3779B1u >> 16) % std::size(COVERS);
	if (!all[index]) {
		(void)drawn_cover(seed);
		const ArtSize size = size_of(Art::Cover);
		Image cover = { size.width, size.height, {} };
		for (int y = 0; y < size.height; y++) {
			for (int x = 0; x < size.width; x++) {
				const ImU32 from = *reinterpret_cast<const ImU32 *>(textures[index]->GetPixelsAt(x * WIDTH / size.width, y * HEIGHT / size.height));
				cover.pixels.push_back(0xFF000000 | (from >> IM_COL32_R_SHIFT & 0xFF) << 16 | (from >> IM_COL32_G_SHIFT & 0xFF) << 8 | (from >> IM_COL32_B_SHIFT & 0xFF));
			}
		}
		const Image blur = blurred(compress(cover, size.levels), Art::Cover);
		ImTextureData *const texture = all[index] = IM_NEW(ImTextureData)();
		texture->Create(ImTextureFormat_RGBA32, blur.width, blur.height);
		for (size_t i = 0; i < blur.pixels.size(); i++)
			reinterpret_cast<ImU32 *>(texture->Pixels)[i] = IM_COL32(blur.pixels[i] >> 16 & 0xFF, blur.pixels[i] >> 8 & 0xFF, blur.pixels[i] & 0xFF, 255);
		texture->SetStatus(ImTextureStatus_WantCreate);
		ImGui::RegisterUserTexture(texture);
	}
	return all[index]->GetTexRef();
}

} // namespace x360
