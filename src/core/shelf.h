// SPDX-License-Identifier: GPL-3.0-or-later
// What the user's servers have, put in order for the screen on another thread, as there may be thousands.
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/game_server.h"
#include "core/library.h"

namespace x360 {

struct Shelf {
	struct Place {
		std::shared_ptr<const ServerIndex> index;
		std::string url;
	};
	std::vector<Place> servers;
	// By name, each with the number of its server from 1, and a path no game on a drive has.
	std::vector<Game> games;
	std::vector<uint32_t> sources; // of each one, in its server's index
	std::vector<uint32_t> sizes[2]; // the places of games by size, and the other way around
	std::vector<uint32_t> names_back;
	// Of each one: what a search looks in, one after the other with a line's end between them, and where each starts.
	std::string words;
	std::vector<uint32_t> starts;
	// By what their paths sum up to, and by title ID, to tell which ones the console has; the names of those without a path; and
	// the places by their own ID.
	std::vector<std::pair<uint32_t, uint32_t>> paths, names;
	std::vector<uint32_t> ids;
	std::vector<std::pair<uint32_t, uint32_t>> titles;

	std::string_view word(size_t at) const { return std::string_view(words).substr(starts[at], starts[at + 1] - starts[at] - 1); }
	// The game with this ID in the server, if there's one.
	std::optional<uint32_t> find(std::string_view id) const;
	const ServerGame &source(size_t at) const { return servers[games[at].server - 1u].index->games[sources[at]]; }
	const std::string &url(size_t at) const { return servers[games[at].server - 1u].url; }
	// Whether it can be played from there, with nothing downloaded: an Xbox 360 game, from a server that allows it.
	bool streams(size_t at) const;
};

std::shared_ptr<const Shelf> make_shelf(std::vector<Shelf::Place> servers);

// Whether each of the shelf's is among these, which are on the drives.
std::vector<bool> find_on_shelf(const Shelf &shelf, const std::vector<Game> &games);
// The places of the shelf's that go with what's being looked for, in the order asked. query is as it's typed.
std::vector<uint32_t> pick_from_shelf(const Shelf &shelf, const std::vector<bool> &hidden, std::string_view query, SortOrder order, bool reversed);
// Whether a name, folded, has every word of a query.
bool has_words(std::string_view folded, std::string_view query);

// Of a game that isn't here yet, as the one who has it says.
Game game_to_come(const ServerGame &source, uint16_t server);
// The ID it has there, from its path.
std::string_view server_id(const Game &game);

} // namespace x360
