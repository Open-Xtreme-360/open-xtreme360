// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace x360 {

// Classic is a folder with a game of the first Xbox.
enum class GameKind { Folder, GameOnDemand, Arcade, Rom, Classic };

// Whether the game is a folder of its own.
inline bool is_folder_game(GameKind kind) { return kind == GameKind::Folder || kind == GameKind::Classic; }

struct Game {
	GameKind kind = GameKind::Folder;
	uint32_t title_id = 0;
	uint8_t disc = 0;
	uint8_t disc_count = 0;
	std::string name; // UTF-8
	std::string path; // the .xex or .xbe, the package, or the other console's game
	std::string system = {}; // the other console's name, for a Rom
	uint64_t size_bytes = 0;   // 0 is unknown, as a folder's is until it's measured
	int64_t last_played = 0;   // seconds since 1970; 0 is never
	uint32_t play_minutes = 0; // 0 is never
	bool favorite = false;
	bool kids = false; // one of those kids mode shows
	uint16_t server = 0; // of a game that isn't here yet, the one of the user's servers that has it, from 1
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

// The file's name without its extension and the (USA) and [!] that collections put after it, but for a disc's number.
std::string rom_name(const std::string &file);

// What a folder's files take, those of its folders included. 0 if it can't be read or stop was set.
uint64_t folder_bytes(const std::string &folder, const std::atomic<bool> *stop = nullptr);

// The folders of its drive's Content with what a game installed: discs, add-ons and updates. Never its saves, nor a game that's
// there itself.
std::vector<std::string> installed_folders(const Game &game);

// What a game takes of its drive, with what it installed or not. A package's own size has to be known already. 0 if it can't be read or stop was set.
uint64_t game_bytes(const Game &game, bool installed, const std::atomic<bool> *stop = nullptr);

// The games in any folder of a drive, down to a few levels, with their sizes. A stop leaves only part of them.
std::vector<Game> find_games(const std::string &drive, const std::atomic<bool> *stop = nullptr);

enum class SortOrder { Name, LastPlayed, PlayTime, Size };

// By its folder: an app, an emulator or a tool, rather than a game.
bool is_app(const Game &game);

// This console first, the first Xbox, and then the others by name. Keeps the order inside each, and returns how many each has.
std::vector<size_t> group_by_platform(std::vector<const Game *> &games);

// Sorts in place. Reversed turns the order around, but games with no size or play yet stay last, and favorites first
// stay first. Ties go by name, so the order never changes by itself.
void sort_games(std::vector<Game> &games, SortOrder order, bool reversed, bool favorites_first);

// Whether a goes before b in that order.
class GameOrder {
public:
	GameOrder(SortOrder order, bool reversed, bool favorites_first) : order_(order), reversed_(reversed), favorites_first_(favorites_first) {}
	// With their names folded, as that takes a while.
	bool operator()(const Game &a, std::string_view a_name, const Game &b, std::string_view b_name) const;

private:
	SortOrder order_;
	bool reversed_, favorites_first_;
};

} // namespace x360
