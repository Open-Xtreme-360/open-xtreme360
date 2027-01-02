// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace x360 {

// What a hard drive says of itself (SMART).
struct DriveHealth {
	// Failing is what the drive itself foresees; Worn has sectors that it lost or can't read.
	enum State { Good, Worn, Failing };
	State state = Good;
	std::string model;
	uint32_t moved_sectors = 0;      // went bad, and others took their place
	uint32_t unreadable_sectors = 0; // wait to be written over, or couldn't be
	std::optional<uint32_t> hours;
	std::optional<int> degrees; // Celsius
};

inline constexpr size_t SMART_BYTES = 512;

// The model in the answer to IDENTIFY DEVICE. Nothing if it makes no sense, or the drive has no SMART turned on.
std::optional<std::string> parse_identity(std::string_view identity);
// The answers to SMART's READ DATA and READ THRESHOLDS, and whether its RETURN STATUS says it's about to fail. Nothing if the
// data's sum is wrong. The thresholds may be missing, as newer drives have none.
std::optional<DriveHealth> parse_health(std::string_view data, std::string_view thresholds, bool fails);

} // namespace x360
