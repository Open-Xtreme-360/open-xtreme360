// SPDX-License-Identifier: GPL-3.0-or-later
// Where the user's own covers are: a folder on the web, or an address that says where each game's is.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <string_view>
#include <vector>

#include "core/library.h"
#include "core/picture.h"

namespace x360 {

// How one did when it was last tried.
enum class CoversState : uint8_t { Trying, Works, Empty, Silent };

// An address as it's typed made whole, empty if it can't be one. It's secure unless it says http. One with {id}, {system} or {name} is kept as it is, and
// any other is a folder.
std::string covers_url(std::string_view typed);
// Where a game's image may be, to try in order: in a folder by its title ID, or by a ROM's name; in an address that says
// where, {id} is the title ID, {name} the ROM's and {system} the long name others give its console, such as
// "Nintendo - Game Boy", and {system_} the same with _ for each space. Empty if the address is of no use for this game.
std::vector<std::string> cover_urls(const std::string &address, const Game &game, Art art);

// The addresses and how each did, in JSON, without the passwords they may have.
std::string covers_json(const std::vector<std::pair<std::string, CoversState>> &addresses);

} // namespace x360
