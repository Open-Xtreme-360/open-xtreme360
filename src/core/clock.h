// SPDX-License-Identifier: GPL-3.0-or-later
// The time from the internet, by SNTP (RFC 4330), and the time zones to choose from.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "core/bytes.h"

namespace x360 {

inline constexpr size_t TIME_PACKET_BYTES = 48;
using TimePacket = std::array<uint8_t, TIME_PACKET_BYTES>;

// What's sent. The mark comes back in the answer, so one meant for someone else isn't taken.
TimePacket time_question(uint64_t mark);
// In seconds since 1970. Nothing if it isn't an answer to that question, or not a date this could be running on.
std::optional<int64_t> read_time(Bytes answer, uint64_t mark);

// Minutes ahead of UTC, from west to east.
std::span<const int> time_zones();
bool is_time_zone(int minutes);
std::string time_zone_name(int minutes);  // "UTC-03:00"
std::string time_zone_posix(int minutes); // as TZ wants it

} // namespace x360
