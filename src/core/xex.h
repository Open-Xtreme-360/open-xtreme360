// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>

#include "core/bytes.h"

namespace x360 {

struct XexIdentity {
	uint32_t title_id = 0;
	uint32_t media_id = 0;
	uint32_t version = 0;
	uint8_t disc = 0;
	uint8_t disc_count = 0;
};

// How much of a .xex to read: its headers come first and fit in this.
inline constexpr size_t XEX_HEADER_BYTES = 64 * 1024;

// Reads the execution info from the start of a .xex; nothing if it isn't one, or is cut short.
std::optional<XexIdentity> read_xex_identity(Bytes data);

} // namespace x360
