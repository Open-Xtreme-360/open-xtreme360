// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/library.h"

#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <memory>
#include <numeric>
#include <sys/stat.h>
#include <utility>

#include "core/file.h"
#include "core/files.h"
#include "core/package.h"
#include "core/text.h"
#include "core/xbe.h"
#include "core/xex.h"

namespace x360 {
namespace {

struct CloseFile {
	void operator()(FILE *file) const { fclose(file); }
};
struct CloseDirectory {
	void operator()(DIR *directory) const { closedir(directory); }
};

std::vector<std::string> list(const std::string &folder, bool directories)
{
	std::vector<std::string> names;
	const std::unique_ptr<DIR, CloseDirectory> directory(opendir(folder.c_str()));
	if (!directory)
		return names;
	while (const dirent *const entry = readdir(directory.get())) {
		const std::string name = entry->d_name;
		if (name.starts_with('.'))
			continue;
		bool is_directory = entry->d_type == DT_DIR;
		// The console's listing always tells; some of a PC's file systems, and links, need a second look.
		if (entry->d_type != DT_DIR && entry->d_type != DT_REG) {
			struct stat info;
			if (stat((folder + "/" + name).c_str(), &info) != 0)
				continue;
			is_directory = S_ISDIR(info.st_mode);
		}
		if (is_directory == directories)
			names.push_back(name);
	}
	return names;
}

// Fills buffer with the file's start and returns what was read.
Bytes read_start(const std::string &path, std::vector<uint8_t> &buffer, size_t bytes)
{
	const std::unique_ptr<FILE, CloseFile> file(fopen(path.c_str(), "rb"));
	if (!file)
		return {};
	buffer.resize(bytes);
	return Bytes(buffer).first(fread(buffer.data(), 1, bytes, file.get()));
}

// The folder's default.xex or default.xbe, or its only .xex, as some apps name theirs. Empty if there's none.
std::string find_program(const std::string &folder)
{
	std::vector<std::string> found;
	for (const std::string &file : list(folder, false)) {
		const std::string key = fold_text(file);
		if (key == "default.xex" || key == "default.xbe")
			return folder + "/" + file;
		if (key.ends_with(".xex"))
			found.push_back(folder + "/" + file);
	}
	return found.size() == 1 ? found[0] : std::string();
}

bool add_folder(const std::string &folder, const std::string &name, std::vector<uint8_t> &buffer, std::vector<Game> &games)
{
	const std::string path = find_program(folder);
	if (path.empty())
		return false;
	Game game;
	if (fold_text(path).ends_with(".xbe")) {
		const auto title = read_xbe_title(read_start(path, buffer, XBE_HEADER_BYTES));
		if (!title)
			return false;
		game.kind = GameKind::Classic;
		game.title_id = *title;
	} else {
		const auto xex = read_xex_identity(read_start(path, buffer, XEX_HEADER_BYTES));
		if (!xex)
			return false;
		game.title_id = xex->title_id;
		game.disc = xex->disc;
		game.disc_count = xex->disc_count;
	}
	game.name = name;
	game.path = path;
	games.push_back(std::move(game));
	return true;
}

bool stopped(const std::atomic<bool> *stop)
{
	return stop && stop->load(std::memory_order_relaxed);
}

// Each folder of root is a game. One without a .xex of its own may keep the game a folder further down, or its discs.
void scan_folders(const std::string &root, const std::atomic<bool> *stop, std::vector<uint8_t> &buffer, std::vector<Game> &games)
{
	for (const std::string &name : list(root, true)) {
		if (stopped(stop))
			return;
		const std::string folder = root + "/" + name;
		if (add_folder(folder, name, buffer, games))
			continue;
		const size_t first = games.size();
		for (const std::string &inner : list(folder, true))
			add_folder(folder + "/" + inner, name + ", " + inner, buffer, games);
		if (games.size() == first + 1)
			games[first].name = name;
	}
}

bool add_package(const std::string &folder, const std::string &file, std::vector<uint8_t> &buffer, std::vector<Game> &games)
{
	const std::string path = folder + "/" + file;
	const auto package = read_package(read_start(path, buffer, PACKAGE_HEADER_BYTES));
	if (!package)
		return false;
	Game game;
	if (package->content_type == static_cast<uint32_t>(ContentType::GameOnDemand))
		game.kind = GameKind::GameOnDemand;
	else if (package->content_type == static_cast<uint32_t>(ContentType::Arcade))
		game.kind = GameKind::Arcade;
	else
		return false;
	const std::string &name = package->name.empty() ? package->title_name : package->name;
	game.title_id = package->title_id;
	game.disc = package->disc;
	game.disc_count = package->disc_count;
	game.name = name.empty() ? file : name;
	game.path = path;
	game.size_bytes = package->size_bytes;
	games.push_back(std::move(game));
	return true;
}

// A folder that's a game isn't looked into further.
void find_in(const std::string &folder, const std::string &name, int levels, const std::atomic<bool> *stop,
	std::vector<uint8_t> &buffer, std::vector<Game> &games)
{
	if (stopped(stop))
		return;
	if (!name.empty() && add_folder(folder, name, buffer, games)) {
		games.back().size_bytes = folder_bytes(folder, stop);
		return;
	}
	for (const std::string &file : list(folder, false)) {
		// Packages have no extension, and a drive of films or photos isn't to be read whole.
		if (!stopped(stop) && !file.contains('.'))
			(void)add_package(folder, file, buffer, games);
	}
	for (const std::string &inner : levels ? list(folder, true) : std::vector<std::string>()) {
		if (!inner.ends_with(".data") && !inner.starts_with('$') && inner != "System Volume Information")
			find_in(folder + "/" + inner, inner, levels - 1, stop, buffer, games);
	}
}

// A game with its name's key, made once for a sort and not at each of its comparisons.
struct Row {
	const Game &game;
	std::string_view key;
};

int compare_names(const Row &a, const Row &b)
{
	if (const int order = a.key.compare(b.key))
		return order;
	return a.game.disc != b.game.disc ? a.game.disc - b.game.disc : a.game.path.compare(b.game.path);
}

// Below 0 if a goes first. A game without the value goes last either way round.
template <typename Value> int compare_largest_first(Value a, Value b, bool reversed)
{
	if (a == b)
		return 0;
	if (a == 0 || b == 0)
		return a == 0 ? 1 : -1;
	return (a > b) != reversed ? -1 : 1;
}

int compare(const Row &x, const Row &y, SortOrder order, bool reversed)
{
	const Game &a = x.game;
	const Game &b = y.game;
	switch (order) {
	case SortOrder::Name: return reversed ? compare_names(y, x) : compare_names(x, y);
	case SortOrder::LastPlayed: return compare_largest_first(a.last_played, b.last_played, reversed);
	case SortOrder::PlayTime: return compare_largest_first(a.play_minutes, b.play_minutes, reversed);
	case SortOrder::Size: return compare_largest_first(a.size_bytes, b.size_bytes, reversed);
	}
	return 0;
}

} // namespace

std::string rom_name(const std::string &file)
{
	std::string name = file.substr(0, file.rfind('.')), disc;
	if (const size_t at = fold_text(name).find("(disc "); at != std::string::npos && at > 0) {
		if (const size_t end = name.find(')', at); end != std::string::npos)
			disc = " " + name.substr(at, end + 1 - at);
	}
	for (const char open : { '(', '[' }) {
		if (const size_t at = name.find(open); at != std::string::npos && at > 0)
			name.resize(at);
	}
	while (name.ends_with(' '))
		name.pop_back();
	return name.empty() ? file : name + disc;
}

namespace {

void scan_roms(const std::string &folder, int levels, const std::vector<RomSystem> &systems, const std::atomic<bool> *stop, std::vector<Game> &games)
{
	const std::vector<std::string> files = list(folder, false);
	// What another file names is part of that game.
	std::vector<std::string> parts;
	for (const std::string &file : files) {
		const std::string name = fold_text(file);
		if (stopped(stop) || !(name.ends_with(".m3u") || name.ends_with(".cue")))
			continue;
		for (const std::string &path : rom_files(folder + "/" + file)) {
			if (path != folder + "/" + file)
				parts.push_back(fold_text(path.substr(folder.size() + 1)));
		}
	}
	for (const std::string &file : files) {
		const size_t dot = file.rfind('.');
		if (stopped(stop) || dot == std::string::npos || std::find(parts.begin(), parts.end(), fold_text(file)) != parts.end())
			continue;
		const std::string extension = fold_text(file.substr(dot + 1));
		const auto system = std::find_if(systems.begin(), systems.end(), [&](const RomSystem &one) {
			return std::find(one.extensions.begin(), one.extensions.end(), extension) != one.extensions.end();
		});
		struct stat info;
		if (system == systems.end() || stat((folder + "/" + file).c_str(), &info) != 0)
			continue;
		Game game;
		game.kind = GameKind::Rom;
		game.name = rom_name(file);
		game.path = folder + "/" + file;
		game.system = system->name;
		for (const std::string &path : rom_files(game.path)) {
			if (stat(path.c_str(), &info) == 0)
				game.size_bytes += file_bytes(info.st_size);
		}
		games.push_back(std::move(game));
	}
	for (const std::string &inner : levels ? list(folder, true) : std::vector<std::string>()) {
		if (!stopped(stop) && fold_text(inner) != "saves")
			scan_roms(folder + "/" + inner, levels - 1, systems, stop, games);
	}
}

} // namespace

std::vector<std::string> rom_files(const std::string &path)
{
	std::vector<std::string> files = { path };
	// An .m3u's own .cue files are read too; they name no lists.
	for (size_t i = 0; i < files.size() && files.size() < 200; i++) {
		const std::string name = fold_text(files[i]);
		const bool list = name.ends_with(".m3u"), sheet = name.ends_with(".cue");
		FILE *const file = (list && i == 0) || sheet ? fopen(files[i].c_str(), "rb") : nullptr;
		if (!file)
			continue;
		char text[16 * 1024];
		const std::string_view all(text, fread(text, 1, sizeof text, file));
		fclose(file);
		for (size_t at = 0; at < all.size();) {
			const size_t end = std::min(all.find_first_of("\r\n", at), all.size());
			std::string_view line = all.substr(at, end - at);
			at = end + 1;
			if (sheet) {
				const size_t open = line.find('"'), close = line.rfind('"');
				const size_t word = line.find_first_not_of(" \t");
				if (word == std::string_view::npos || !fold_text(std::string(line.substr(word))).starts_with("file ") || close == open)
					continue;
				line = line.substr(open + 1, close - open - 1);
			}
			// Only files beside it: nothing it names may reach another folder.
			if (line.empty() || line.starts_with('#') || line.find_first_of("/\\:") != std::string_view::npos || line == "..")
				continue;
			const std::string found = path.substr(0, path.find_last_of('/') + 1) + std::string(line);
			if (std::find(files.begin(), files.end(), found) == files.end())
				files.push_back(found);
		}
	}
	return files;
}

bool is_app(const Game &game)
{
	const std::string path = fold_text(game.path);
	for (const char *const folder : { "/apps/", "/emulators/", "/homebrew/", "/tools/" }) {
		if (path.contains(folder))
			return true;
	}
	return false;
}

std::vector<size_t> group_by_platform(std::vector<const Game *> &games)
{
	const auto platform = [](const Game &game) { return std::pair(game.kind == GameKind::Rom ? 2 : game.kind == GameKind::Classic ? 1 : 0, std::string_view(game.system)); };
	// There are few, and one's most often the same as the last.
	struct Group {
		std::pair<int, std::string_view> platform;
		std::vector<const Game *> games;
	};
	std::vector<Group> groups;
	size_t last = 0;
	for (const Game *const game : games) {
		const auto its = platform(*game);
		if (last >= groups.size() || groups[last].platform != its)
			last = static_cast<size_t>(std::find_if(groups.begin(), groups.end(), [&](const Group &group) { return group.platform == its; }) - groups.begin());
		if (last == groups.size())
			groups.push_back({ its, {} });
		groups[last].games.push_back(game);
	}
	std::sort(groups.begin(), groups.end(), [](const Group &a, const Group &b) { return a.platform < b.platform; });
	games.clear();
	std::vector<size_t> counts;
	for (const Group &group : groups) {
		counts.push_back(group.games.size());
		games.insert(games.end(), group.games.begin(), group.games.end());
	}
	return counts;
}

bool GameOrder::operator()(const Game &a, std::string_view a_name, const Game &b, std::string_view b_name) const
{
	if (favorites_first_ && a.favorite != b.favorite)
		return a.favorite;
	const int result = compare({ a, a_name }, { b, b_name }, order_, reversed_);
	return result != 0 ? result < 0 : compare_names({ a, a_name }, { b, b_name }) < 0;
}

void sort_games(std::vector<Game> &games, SortOrder order, bool reversed, bool favorites_first)
{
	std::vector<std::string> names;
	names.reserve(games.size());
	for (const Game &game : games)
		names.push_back(fold_text(game.name));
	// Places are sorted, not the games themselves, which are large to move.
	std::vector<uint32_t> places(games.size());
	std::iota(places.begin(), places.end(), 0u);
	const GameOrder before(order, reversed, favorites_first);
	std::sort(places.begin(), places.end(), [&](uint32_t i, uint32_t j) { return before(games[i], names[i], games[j], names[j]); });
	std::vector<Game> sorted;
	sorted.reserve(games.size());
	for (const uint32_t place : places)
		sorted.push_back(std::move(games[place]));
	games = std::move(sorted);
}

uint64_t folder_bytes(const std::string &folder, const std::atomic<bool> *stop)
{
	uint64_t bytes = 0;
	for (const FileEntry &entry : list_entries(folder)) {
		if (stopped(stop))
			return 0;
		if (!entry.name.starts_with('.'))
			bytes += entry.folder ? folder_bytes(folder + "/" + entry.name, stop) : entry.bytes;
	}
	return stopped(stop) ? 0 : bytes;
}

std::vector<std::string> installed_folders(const Game &game)
{
	const size_t drive = game.path.find(":/");
	if (!game.title_id || is_app(game) || drive == std::string::npos)
		return {};
	char title[9];
	snprintf(title, sizeof title, "%08X", static_cast<unsigned>(game.title_id));
	std::vector<std::string> folders;
	for (const char *const type : { "00000002", "00004000", "000B0000" }) {
		const std::string folder = game.path.substr(0, drive + 2) + "Content/0000000000000000/" + title + "/" + type;
		struct stat info;
		if (stat(folder.c_str(), &info) == 0 && S_ISDIR(info.st_mode))
			folders.push_back(folder);
	}
	return folders;
}

uint64_t game_bytes(const Game &game, bool installed, const std::atomic<bool> *stop)
{
	uint64_t bytes = is_folder_game(game.kind) || !game.size_bytes ? folder_bytes(game.path.substr(0, game.path.rfind('/')), stop) : game.size_bytes;
	if (!bytes || !installed)
		return bytes;
	for (const std::string &folder : installed_folders(game))
		bytes += folder_bytes(folder, stop);
	return stopped(stop) ? 0 : bytes;
}

std::vector<Game> find_games(const std::string &drive, const std::atomic<bool> *stop)
{
	// Content's own packages are four folders down.
	constexpr int LEVELS = 4;
	std::vector<uint8_t> buffer;
	std::vector<Game> games;
	find_in(drive.ends_with('/') ? drive.substr(0, drive.size() - 1) : drive, "", LEVELS, stop, buffer, games);
	sort_games(games, SortOrder::Size, false, false);
	return games;
}

std::vector<Game> scan_library(const LibraryRoots &roots, const std::atomic<bool> *stop)
{
	std::vector<uint8_t> buffer;
	std::vector<Game> games;
	for (const std::string &root : roots.folders)
		scan_folders(root, stop, buffer, games);
	for (const std::string &root : roots.contents) {
		for (const std::string &title : list(root, true)) {
			if (stopped(stop))
				break;
			for (const char *const type : { "/00007000", "/000D0000" }) {
				const std::string folder = root + "/" + title + type;
				for (const std::string &file : list(folder, false))
					(void)add_package(folder, file, buffer, games);
			}
		}
	}
	constexpr int ROM_LEVELS = 3;
	for (const std::string &root : roots.systems.empty() ? std::vector<std::string>() : roots.roms)
		scan_roms(root, ROM_LEVELS, roots.systems, stop, games);
	sort_games(games, SortOrder::Name, false, false);
	return games;
}

} // namespace x360
