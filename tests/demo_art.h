// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

#include "imgui.h"

namespace x360 {

// A cover for each of the made-up games, always the same one for the same seed. Each is drawn at its first use.
ImTextureRef drawn_cover(uint32_t seed);
ImTextureRef blurred_cover(uint32_t seed);

} // namespace x360
