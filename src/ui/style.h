// SPDX-License-Identifier: GPL-3.0-or-later
// What the screens' files share.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace x360 {

inline constexpr uint32_t INK = 0xF3F5F4, DIM = 0xB9C1BD, TAB_DIM = 0xAAB3AF, HINT = 0xDBE1DE, KEY_EDGE = 0x6D7672, EDGE = 0x8B9590,
						  STAR = 0xF2CF4A, WARM = 0xFF8A78, GOOD = 0x5BD778, BAD = 0xFF6459, DARK = 0x0A0C0E;
inline constexpr float LEFT = 64, WIDTH = 1152, RIGHT = LEFT + WIDTH;
inline constexpr float PANEL = 400;
inline constexpr float MARGIN = 72; // the screens' left edge, inside what every TV shows
inline constexpr float LEFT_PANEL = MARGIN + PANEL - 32;
// Of a section of Settings.
inline constexpr float PANE = 356, PANE_WIDTH = RIGHT - PANE, INSIDE = PANE + 32, INSIDE_WIDTH = PANE_WIDTH - 64;

// Icons, on a square of 24 units, drawn as outlines.
inline constexpr std::string_view ICON_APP = "M4 4h6v6H4zM14 4h6v6h-6zM4 14h6v6H4zM14 14h6v6h-6z",
								  ICON_SETTING = "M4 7h9M17 7h3M15 5v4M4 17h3M11 17h9M9 15v4", ICON_FILE = "M3 6h6l2 3h10v10H3z",
								  ICON_CHECK = "M6 12.5L10.5 17L18.5 8", ICON_DOWNLOAD = "M12 3V15M7 10.5L12 15.5L17 10.5M4 20H20",
								  ICON_CROSS = "M7 7L17 17M17 7L7 17", ICON_PEN = "M4 20L5 16L16 5L19 8L8 19ZM14 7L17 10",
								  ICON_NOTHING = "M8 3H14L19 8V17M14 3V8H19M19 21H5V6M3 3L21 21",
								  ICON_WARNING = "M12 4L22 20H2ZM12 10V14.5M12 17V17.4";

inline std::string degrees(float celsius) { return std::to_string(std::lround(celsius)) + "°"; }

// Covers the same ground each second whatever the frame rate, slower as it gets there.
inline void approach(float &value, float target, float seconds, float close = 0.2f)
{
	value += (target - value) * (1 - std::exp(-18 * seconds));
	if (std::fabs(target - value) < close)
		value = target;
}

// Whole, however many bytes it takes in UTF-8.
inline std::string first_letter(const std::string &name)
{
	size_t bytes = name.empty() ? 0 : 1;
	while (bytes < name.size() && (static_cast<unsigned char>(name[bytes]) & 0xC0) == 0x80)
		bytes++;
	return name.substr(0, bytes);
}

} // namespace x360
