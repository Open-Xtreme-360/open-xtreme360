// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace x360 {

enum class GameKind { Folder, GameOnDemand, Arcade, Rom };

struct Game {
	GameKind kind = GameKind::Folder;
	uint32_t title_id = 0;
	uint8_t disc = 0;
	uint8_t disc_count = 0;
	std::string name; // UTF-8
	std::string path; // the .xex, the package, or the other console's game
	std::string system = {}; // the other console's name, for a Rom
	uint64_t size_bytes = 0;   // 0 is unknown, as a folder's is until it's measured
	int64_t last_played = 0;   // seconds since 1970; 0 is never
	uint32_t play_minutes = 0; // 0 is never
	bool favorite = false;
};

// Another console whose games a plug-in plays.
struct RomSystem {
	std::string name;                    // such as "NES", which also tells it apart
	std::vector<std::string> extensions; // in small letters, without the dot
	std::string program;                 // the .xex that plays them
};

// A game's file and those it names, as a CD's .cue names its tracks and an .m3u its discs, all in the same folder.
std::vector<std::string> rom_files(const std::string &path);

struct LibraryRoots {
	std::vector<std::string> folders;  // each holds one folder per game or app
	std::vector<std::string> contents; // each is a Content folder's 0000000000000000
	std::vector<std::string> roms = {};  // each holds other consoles' games, in folders or not
	std::vector<RomSystem> systems = {}; // those that can be played
};

// Finds the games under roots, sorted by name. What can't be read is left out; a missing root isn't an error.
// Setting stop from another thread ends it early, with only part of the games.
std::vector<Game> scan_library(const LibraryRoots &roots, const std::atomic<bool> *stop = nullptr);

// What a folder's files take, those of its folders included. 0 if it can't be read or stop was set.
uint64_t folder_bytes(const std::string &folder, const std::atomic<bool> *stop = nullptr);

// The games in any folder of a drive, down to a few levels, with their sizes. A stop leaves only part of them.
std::vector<Game> find_games(const std::string &drive, const std::atomic<bool> *stop = nullptr);

enum class SortOrder { Name, LastPlayed, PlayTime, Size };

// Sorts in place. Reversed turns the order around, but games with no size or play yet stay last, and favorites first
// stay first. Ties go by name, so the order never changes by itself.
void sort_games(std::vector<Game> &games, SortOrder order, bool reversed, bool favorites_first);

} // namespace x360
