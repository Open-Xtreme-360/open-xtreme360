// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

#include "imgui.h"

namespace x360 {

// A drawn cover for a game that has none: always the same one for the same game. Each is drawn at its first use.
ImTextureRef drawn_cover(uint32_t seed);

} // namespace x360
