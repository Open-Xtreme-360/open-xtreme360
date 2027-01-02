// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace x360 {

constexpr uint32_t SAFE_BLUE = 0x3F9BFF;

// A theme.json, the file people share. Colors are 0xRRGGBB.
struct Theme {
	std::string name = "Xtreme360";
	uint32_t accent = 0x4CCB6C;
	uint32_t background_top = 0x151918;
	uint32_t background_bottom = 0x151918;
	uint32_t surface = 0x222827;
	int corner_radius = 16; // pixels at 720p, 0 to 32
	int shadow = 40;        // strength, 0 to 100
	int transition = 2;       // how one screen gives way to another: 0 at once, 1 fading, 2 sliding, 3 growing
	int transition_speed = 1; // 0 fast, 1 normal, 2 slow

	bool operator==(const Theme &) const = default;
};

// Never fails: a missing or invalid value keeps the default one, and out of range numbers go to the nearest valid.
Theme parse_theme(std::string_view json);
std::string write_theme(const Theme &theme);

// One of those to choose from: the launcher's own, or a .json that the user put in its themes folder.
// Whatever their names.
[[nodiscard]] bool same_look(const Theme &a, const Theme &b);

struct ThemeFile {
	Theme theme;
	std::string file = {}; // its path; empty for the launcher's
};
constexpr size_t THEMES_MAX = 12; // with the user's
const std::vector<ThemeFile> &own_themes();
// With the background and the surface darkened if light text on them couldn't be read.
Theme readable(Theme theme);
// With a blue accent, which who doesn't see red or green tells from all else. One that's blue or has no color stays.
Theme safe_colors(Theme theme);
// Black behind, and an accent that stands out on it.
Theme high_contrast(Theme theme);
// The ones in a folder that are themes, by name.
std::vector<ThemeFile> read_themes(const std::string &folder);

struct Hsv {
	float hue = 0;        // 0 to 360
	float saturation = 0; // 0 to 1
	float value = 0;      // 0 to 1
};
uint32_t color_of(const Hsv &hsv);
Hsv hsv_of(uint32_t color);

// Makes the background and the surface from one color, darkened as far as light text on them needs.
void set_background(Theme &theme, uint32_t color);
// WCAG's, from 1 to 21.
double contrast(uint32_t a, uint32_t b);

// Black or white, whichever reads better on the color.
uint32_t text_color_on(uint32_t color);

} // namespace x360
