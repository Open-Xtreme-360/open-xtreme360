// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/library.h"

namespace x360 {

inline constexpr size_t LIBRARY_BYTES_MAX = 8 * 1024 * 1024;

// What library.json keeps, so the list shows at once when the launcher opens and a scan then brings it up to date.
struct SavedLibrary {
	std::vector<Game> games;
	// Games the last scan didn't find, as on a USB drive that's unplugged: their play time and favorites wait here.
	std::vector<Game> away;
};

// Never fails: an entry that makes no sense is left out, and a damaged file gives an empty library.
SavedLibrary parse_library(std::string_view text);
std::string write_library(const SavedLibrary &library);

// What a scan found, with what was known of each game: play time, last time, favorite and a folder's measured size. A
// game that moved is known by its title ID and disc, if only one was missing and only one is new.
SavedLibrary merge_library(std::vector<Game> scanned, const SavedLibrary &known);

// Whole or not at all: the text goes to a file beside it, which then takes its place.
bool save_file(const std::string &path, std::string_view text);
// Empty if there's no file, or it's over the limit.
std::string load_file(const std::string &path, size_t bytes_max);

} // namespace x360
