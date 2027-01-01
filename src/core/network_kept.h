// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace x360 {

// What came of each game that's played over the network stays in a folder of root with its ID (plugin/network_cache.h). Makes
// that folder ready: emptied if the game isn't what it was, which stamp tells, and with the games played the longest ago
// taken out if it wouldn't fit. Returns how many blocks it may have, 0 if none can be kept.
uint32_t make_network_room(const std::string &root, const std::string &id, const std::string &stamp, uint64_t blocks,
	const std::function<uint64_t()> &free_bytes);
// What's kept of one, once it's downloaded.
void forget_network_game(const std::string &root, const std::string &id);

} // namespace x360
