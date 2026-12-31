// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace x360 {

enum class GameKind { Folder, GameOnDemand, Arcade };

struct Game {
	GameKind kind = GameKind::Folder;
	uint32_t title_id = 0;
	uint8_t disc = 0;
	uint8_t disc_count = 0;
	std::string name; // UTF-8
	std::string path; // the default.xex, or the package
	uint64_t size_bytes = 0; // 0 is unknown, as a folder's is until it's measured
};

struct LibraryRoots {
	std::vector<std::string> folders;  // each holds one folder per game, with its default.xex
	std::vector<std::string> contents; // each is a Content folder's 0000000000000000
};

// Finds the games under roots, sorted by name. What can't be read is left out; a missing root isn't an error.
std::vector<Game> scan_library(const LibraryRoots &roots);

} // namespace x360
