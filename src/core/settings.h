// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/library.h"
#include "core/sounds.h"

namespace x360 {

enum class Layout { Covers, Mosaic, Showcase, List };
enum class CoverSize { Small, Medium, Large };
enum class GamesShown { All, Here, Servers, Coming };
enum class HomeSide { Recent, Favorites, MostPlayed };

// What the options panels and Settings change, kept in settings.json. The look is the theme's.
struct Settings {
	Layout layout = Layout::Showcase;
	CoverSize size = CoverSize::Medium;
	SortOrder sort = SortOrder::Name;
	bool reversed = false;
	bool favorites_first = false;
	bool show_names = true;
	bool by_platform = false; // under a title for each
	GamesShown games_shown = GamesShown::All; // while there's a server
	HomeSide home_side = HomeSide::Recent; // the games beside the last played
	bool apps_list = false;
	SortOrder apps_sort = SortOrder::Name;
	bool files_by_folder = false;
	bool files_by_name = false; // rather than the largest first
	bool system_partitions = false;
	std::string language = {}; // such as "pt-BR"; empty follows the console's
	bool ftp = false;
	bool check_updates = true; // the launcher's and the plug-ins', once each time it opens
	bool auto_update = false;  // and installs them by itself
	bool set_clock = true;     // the console's, from the internet
	bool hide_private = false; // addresses and the FTP password become dots, to record the screen
	bool assistants = false;   // may open games and see the screen, over FTP
	SoundStyle sounds = SoundStyle::Soft; // as the screens are used
	int fan = 0;               // in percent, from FAN_LEAST on; 0 leaves it to the console
	// Accessibility's.
	bool large_text = false, high_contrast = false, less_motion = false, safe_colors = false;
	bool kids = false;          // only the games that are for them, and nothing else
	std::string kids_pin = {};  // as core/pin.h keeps it
	bool save_backup = false; // to the first server that takes the saves
	int bad_sectors = 0; // of the hard drive, when it was last told
	static constexpr int CONSOLES_ZONE = 9999;
	int time_zone = CONSOLES_ZONE; // minutes ahead of UTC

	std::vector<std::string> covers = {}; // the addresses of the user's own, looked in by this order
	std::vector<std::string> servers = {}; // the addresses of the user's own, with games
	std::vector<std::string> plugins_on = {}; // by their ids; the others are as if they weren't installed

	std::string news_seen = {}; // the version whose news were shown, such as "0.0.4"

	bool operator==(const Settings &) const = default;
};

constexpr size_t COVERS_ADDRESSES_MAX = 5;
// What the fan can be told, in steps. Under FAN_IN_GAMES it's only for the launcher: a game that warms the console up gets the
// console's own control, as nothing here is running to look after it.
constexpr int FAN_LEAST = 50, FAN_MOST = 100, FAN_STEP = 10, FAN_IN_GAMES = 70;
// What the fan is to do as the temperatures are: 0, the console's own control, once any is too high and until it's well under.
int fan_for(int wanted, float hottest, bool &resting);

// Never fails: a missing or invalid value keeps the default one.
Settings parse_settings(std::string_view json);
std::string write_settings(const Settings &settings);

} // namespace x360
