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
	std::string category;        // chosen by the user; empty is none
	uint64_t size_bytes = 0;     // 0 is unknown, as a folder's is until it's measured
	int64_t last_played = 0;     // seconds since 1970; 0 is never
	uint32_t times_played = 0;
};

struct LibraryRoots {
	std::vector<std::string> folders;  // each holds one folder per game, with its default.xex
	std::vector<std::string> contents; // each is a Content folder's 0000000000000000
};

// Finds the games under roots, sorted by name. What can't be read is left out; a missing root isn't an error.
std::vector<Game> scan_library(const LibraryRoots &roots);

enum class SortOrder { Recent, Name, Category, MostPlayed, Size };

// Sorts in place. Reversed turns the order around, but games with no category, size or play yet stay last. Ties go by
// name, so the order never changes by itself.
void sort_games(std::vector<Game> &games, SortOrder order, bool reversed);

// The next order for RT, or the one before for LT, going around at the ends.
SortOrder next_order(SortOrder order, int step);

} // namespace x360
