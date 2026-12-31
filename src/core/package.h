// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>

#include "core/bytes.h"

namespace x360 {

enum class ContentType : uint32_t {
	InstalledGame = 0x00004000,
	GameOnDemand = 0x00007000,
	Arcade = 0x000D0000,
};

// The header of an STFS or SVOD package (CON, LIVE or PIRS), as games on demand and arcade games have.
struct PackageInfo {
	uint32_t content_type = 0;
	uint32_t title_id = 0;
	uint32_t media_id = 0;
	uint8_t disc = 0;
	uint8_t disc_count = 0;
	uint64_t size_bytes = 0;
	std::string name;       // UTF-8, the package's own name
	std::string title_name; // UTF-8, the game's name, which may be empty
	Bytes thumbnail;        // PNG inside the data given, empty if there is none
};

// How much of a package to read: every field above is within it.
inline constexpr size_t PACKAGE_HEADER_BYTES = 0x971A;

std::optional<PackageInfo> read_package(Bytes data);

} // namespace x360
