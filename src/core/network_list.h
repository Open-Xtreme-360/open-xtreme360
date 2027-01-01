// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <vector>

#include "core/game_server.h"

namespace x360 {

// The files of a game that's played from a server, as the plug-in that reads them takes them (play/network_link.h).
std::string network_list(const std::vector<ServerFile> &files);

// Where a server is and what's asked of it, from its address. Nothing for one that isn't on plain HTTP, which is all that
// plug-in speaks.
struct NetworkPlace {
	std::string host;
	uint16_t port = 80;
	std::string folder;  // such as "/"
	std::string headers; // of every request, each with its line's end
};
std::optional<NetworkPlace> network_place(const std::string &url);

} // namespace x360
