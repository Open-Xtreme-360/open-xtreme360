// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/library.h"

namespace x360 {

// A plug-in is a folder of Xtreme360/plugins with a plugin.json, which docs/plugins.md describes. It may have a program
// of its own to open, programs that play other consoles' games, one that stays loaded while games run, or all of them.

struct PluginFile {
	std::string name, sha256; // in lower case hexadecimal
	uint64_t bytes = 0;
};

struct Plugin {
	std::string id, version, author, license;
	std::string launcher; // the launcher's version it needs, at least
	std::map<std::string, std::string> names, notes; // by language, always in "en"
	std::map<std::string, std::vector<std::string>> steps; // how to use it, by language; may be empty
	std::string program;  // what opens it; empty if there's nothing to open
	std::string resident; // what stays loaded; empty if nothing does
	std::vector<RomSystem> systems;
	std::vector<std::string> opens; // how the files its program opens end, in lower case, such as "txt"
	std::vector<PluginFile> files;
	std::string url;  // the folder its files are in on the network; only from the catalog
	std::string json; // all of the above as it's kept in plugin.json

	uint64_t bytes() const;
	const PluginFile *file(const std::string &name) const; // null if there's none
	bool can_open(std::string_view file_name) const;
	// In this language, or in English.
	const std::string &name(const std::string &language) const;
	const std::string &note(const std::string &language) const;
	const std::vector<std::string> &how_to_use(const std::string &language) const;
};

// Nothing if anything in it doesn't make sense, such as a file's name that would leave the plug-in's folder.
std::optional<Plugin> parse_plugin(std::string_view json);

inline constexpr char PLUGINS_FOLDER[] = "game:/plugins";

// Stands for a plug-in where its pictures are asked for: cover.png and background.png in its folder, as beside a game.
Game plugin_face(const Plugin &plugin);

// A game its author lets everyone have, for one of the consoles the emulators play. It comes from the author's own address.
struct FreeGame {
	std::string id, name, author, license;
	std::string source; // the author's page
	std::string system; // such as "Game Boy", which is also its folder in Roms
	std::map<std::string, std::string> notes; // by language, always in "en"
	PluginFile file;
	std::string url; // the file's
	bool here = false; // on the hard drive

	const std::string &note(const std::string &language) const;
	std::string path() const { return system + "/" + file.name; } // in Roms
};
// Before its id, where a plug-in's is asked for, as no plug-in's has a slash.
inline constexpr char FREE_GAME[] = "games/";

// The plug-ins and the games that can be installed from the launcher, as the project publishes and signs them.
struct Catalog {
	uint32_t number = 0; // goes up with each change, so that an old one can't come back
	std::vector<Plugin> plugins;
	std::vector<FreeGame> games;
};
std::optional<Catalog> parse_catalog(std::string_view json);

// Of the plug-ins the console stopped on as they started: once may be someone turning it off, so they're only turned off
// the second time in a row. All are lists of ids, a line each.
struct PluginStops {
	std::string once, off;
};
PluginStops judge_stops(std::string_view now, std::string_view before);
// Whether a list of ids has this one.
bool has_id(std::string_view ids, std::string_view id);

} // namespace x360
