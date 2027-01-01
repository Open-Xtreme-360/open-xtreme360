// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/library.h"

namespace x360 {

enum class Layout { Covers, Mosaic, Showcase, List };
enum class CoverSize { Small, Medium, Large };
enum class HomeSide { Recent, Favorites, MostPlayed };

// What the options panels and Settings change, kept in settings.json. The look is the theme's.
struct Settings {
	Layout layout = Layout::Covers;
	CoverSize size = CoverSize::Medium;
	SortOrder sort = SortOrder::Name;
	bool reversed = false;
	bool favorites_first = false;
	bool show_names = true;
	HomeSide home_side = HomeSide::Recent; // the games beside the last played
	bool apps_list = false;
	SortOrder apps_sort = SortOrder::Name;
	bool files_by_folder = false;
	bool files_by_name = false; // rather than the largest first
	bool system_partitions = false;
	std::string language = {}; // such as "pt-BR"; empty follows the console's
	bool ftp = false;
	bool check_updates = true; // once each time it opens
	bool other_pads = true;    // lets controllers that aren't the original's work

	std::vector<std::string> servers = {}; // the addresses of the user's own, with games
	std::vector<std::string> plugins_off = {}; // the ids of those that would stay loaded while games run

	bool operator==(const Settings &) const = default;
};

// Never fails: a missing or invalid value keeps the default one.
Settings parse_settings(std::string_view json);
std::string write_settings(const Settings &settings);

} // namespace x360
