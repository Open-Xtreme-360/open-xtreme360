// SPDX-License-Identifier: GPL-3.0-or-later
// The pictures Aurora keeps, which some apps bring with them: textures as its own drawing wants them.
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "core/bytes.h"

namespace x360 {

struct AuroraPicture {
	int width = 0, height = 0;
	std::vector<uint8_t> pixels; // red, green, blue, alpha
};

// A file holds up to 25 pictures, each in the place of its kind.
constexpr size_t AURORA_COVER = 2, AURORA_BACKGROUND = 4;

bool is_aurora_art(Bytes file);
// Nothing if it isn't there, or isn't packed the way Aurora does it.
std::optional<AuroraPicture> read_aurora_art(Bytes file, size_t place, int pixels_max);

} // namespace x360
