// SPDX-License-Identifier: GPL-3.0-or-later
// What the screens' files share.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/theme.h"
#include "ui/motion.h"

namespace x360 {

// These change with what's chosen in Accessibility, once a frame.
inline uint32_t INK, DIM, TAB_DIM, HINT, KEY_EDGE, EDGE, STAR, WARM, GOOD, BAD;
// The console's parts in their graphs, in an order whose neighbors are told apart by those who don't see every color too.
inline uint32_t CPU_COLOR, GPU_COLOR, MEMORY_COLOR;
inline constexpr uint32_t DARK = 0x0A0C0E, X_BLUE = 0x6DB3FF;
inline void choose_inks(bool high_contrast, bool safe_colors)
{
	INK = high_contrast ? 0xFFFFFF : 0xF3F5F4;
	DIM = high_contrast ? 0xEDF1EF : 0xB9C1BD;
	TAB_DIM = high_contrast ? 0xE0E6E3 : 0xAAB3AF;
	HINT = high_contrast ? 0xFFFFFF : 0xDBE1DE;
	KEY_EDGE = high_contrast ? 0xC4CCC8 : 0x6D7672;
	EDGE = high_contrast ? 0xC4CCC8 : 0x8B9590;
	// Green and yellow are almost the same to who doesn't see red or green. These are far apart to all.
	STAR = safe_colors ? 0xFFE07A : 0xF2CF4A;
	WARM = safe_colors ? 0xFF9A4D : 0xFF8A78;
	GOOD = safe_colors ? SAFE_BLUE : 0x5BD778;
	BAD = safe_colors ? 0xF06A12 : 0xFF6459;
	CPU_COLOR = safe_colors ? SAFE_BLUE : 0x338CED;
	GPU_COLOR = safe_colors ? 0xF06A12 : 0xE76624;
	MEMORY_COLOR = safe_colors ? 0xFFE07A : 0x00A888;
}
inline constexpr uint32_t RAM_VIOLET = 0x9887EF;
// Every text's size: keys' names, notes, what's read, headings, a screen's title, and a game's name or a large number.
inline constexpr float CAP = 14, NOTE = 18, BODY = 20, HEAD = 24, TITLE = 30, HERO = 52;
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
								  ICON_PLAY = "M8 5.5C8 4 9.2 3.6 10.3 4.3L20 10.6C21 11.3 21 12.7 20 13.4L10.3 19.7C9.2 20.4 8 20 8 18.5Z",
								  ICON_TROPHY = "M7 4H17V10C17 13 15 15 12 15C9 15 7 13 7 10ZM12 15V20M8 20H16M7 6H4C4 9 5 11 7.5 11M17 6H20C20 9 19 11 16.5 11",
								  ICON_WARNING = "M12 4L22 20H2ZM12 10V14.5M12 17V17.4";

inline std::string degrees(float celsius) { return std::to_string(std::lround(celsius)) + "°"; }

// Covers the same ground each second whatever the frame rate, slower as it gets there.
inline void approach(float &value, float target, float seconds, float close = 0.2f)
{
	value += (target - value) * (1 - std::exp(-18 * seconds));
	if (still || std::fabs(target - value) < close)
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
