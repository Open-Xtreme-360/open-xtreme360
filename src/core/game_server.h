// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace x360 {

// A server of the user's own, with copies of their own games: a folder on the web laid out as the console's hard drive
// is, with a games.json that lists them. docs/server.md describes it. The launcher comes with none.

struct ServerGame {
	std::string id, name;
	std::string system; // such as "Xbox 360" or "PS1", only to be shown
	uint64_t bytes = 0;
	std::string files; // the address of its list, within the server
	// Where the file that makes it show in the library goes, such as "Roms/GBC/uCity.gbc", and an Xbox game's title ID. Either
	// may be missing.
	std::string path = {};
	uint32_t title_id = 0;
	bool streaming = true; // where the server allows it: not if the game needs something on the hard drive
	bool operator==(const ServerGame &) const = default;
};

struct ServerIndex {
	std::string name;
	std::vector<ServerGame> games;
	bool saves = false; // whether it keeps copies of the console's saves
	bool streaming = false; // whether its Xbox 360 games may be played from there: only if it says so
	bool operator==(const ServerIndex &) const = default;
};
std::optional<ServerIndex> parse_server(std::string_view json);

struct ServerFile {
	std::string path; // on the server and on the hard drive alike, such as "Roms/PS1/Game.cue"
	uint64_t bytes = 0;
	std::vector<std::string> blocks; // the sha256 of each SERVER_BLOCK of it, in lower case hexadecimal
};
constexpr uint64_t SERVER_BLOCK = 4 * 1024 * 1024;

// A game's files, the one that makes it show in the library last. Nothing if any of them would go where games don't.
std::optional<std::vector<ServerFile>> parse_server_files(std::string_view json);

// An address as it's typed made whole: "192.168.0.5:8360" is "http://192.168.0.5:8360/". Empty if it can't be one.
std::string server_url(std::string_view typed);
// Without the password it may have.
std::string shown_url(const std::string &url);
// A path's, within a server's address.
std::string url_of(const std::string &server, std::string_view path);

} // namespace x360
