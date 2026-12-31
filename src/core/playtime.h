// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace x360 {

// How long a game was played, as the resident plugin (plugin/playtime.c) writes it: the seconds on a line, then the
// game's path on another.
struct Played {
	std::string path;
	uint32_t seconds = 0;
};
// Nothing if the text isn't whole, as when the power went while it was being written.
std::optional<Played> parse_played(std::string_view text);

// What to add to a game's play time, to the nearest minute.
uint32_t minutes_played(uint32_t seconds);

} // namespace x360
