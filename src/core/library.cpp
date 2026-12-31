// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/library.h"

#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <memory>
#include <sys/stat.h>
#include <utility>

#include "core/package.h"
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
		struct stat info;
		if (name.starts_with('.') || stat((folder + "/" + name).c_str(), &info) != 0)
			continue;
		if (S_ISDIR(info.st_mode) == directories)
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

void scan_folders(const std::string &root, std::vector<uint8_t> &buffer, std::vector<Game> &games)
{
	for (const std::string &name : list(root, true)) {
		const std::string path = root + "/" + name + "/default.xex";
		if (const auto xex = read_xex_identity(read_start(path, buffer, XEX_HEADER_BYTES)))
			games.push_back(Game{ GameKind::Folder, xex->title_id, xex->disc, xex->disc_count, name, path, {} });
	}
}

void scan_packages(const std::string &title_folder, const char *type, GameKind kind, std::vector<uint8_t> &buffer,
	std::vector<Game> &games)
{
	const std::string folder = title_folder + "/" + type;
	for (const std::string &file : list(folder, false)) {
		const std::string path = folder + "/" + file;
		const auto package = read_package(read_start(path, buffer, PACKAGE_HEADER_BYTES));
		if (!package)
			continue;
		const std::string &name = package->name.empty() ? package->title_name : package->name;
		Game game{ kind, package->title_id, package->disc, package->disc_count, name.empty() ? file : name, path, {} };
		game.size_bytes = package->size_bytes;
		games.push_back(std::move(game));
	}
}

// The name in lower case and without Latin accents, so that "Última" sorts under U.
std::string sort_key(const std::string &name)
{
	// U+00C0 to U+00FF, which UTF-8 writes as C3 80 to C3 BF; a dot keeps the character as it is.
	constexpr char BASE[] = "aaaaaaaceeeeiiii.nooooo.ouuuuy..aaaaaaaceeeeiiii.nooooo.ouuuuy.y";
	std::string key;
	for (size_t i = 0; i < name.size(); i++) {
		const auto c = static_cast<unsigned char>(name[i]);
		const auto next = static_cast<unsigned char>(i + 1 < name.size() ? name[i + 1] : 0);
		if (c == 0xC3 && next >= 0x80 && next <= 0xBF && BASE[next - 0x80] != '.') {
			key += BASE[next - 0x80];
			i++;
		} else {
			key += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : static_cast<char>(c);
		}
	}
	return key;
}

int compare_text(const std::string &a, const std::string &b)
{
	return sort_key(a).compare(sort_key(b));
}

int compare_names(const Game &a, const Game &b)
{
	if (const int order = compare_text(a.name, b.name))
		return order;
	return a.disc != b.disc ? a.disc - b.disc : a.path.compare(b.path);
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

int compare(const Game &a, const Game &b, SortOrder order, bool reversed)
{
	switch (order) {
	case SortOrder::Recent: return compare_largest_first(a.last_played, b.last_played, reversed);
	case SortOrder::MostPlayed: return compare_largest_first(a.times_played, b.times_played, reversed);
	case SortOrder::Size: return compare_largest_first(a.size_bytes, b.size_bytes, reversed);
	case SortOrder::Name: return reversed ? compare_names(b, a) : compare_names(a, b);
	case SortOrder::Category:
		if (a.category.empty() != b.category.empty())
			return a.category.empty() ? 1 : -1;
		return reversed ? compare_text(b.category, a.category) : compare_text(a.category, b.category);
	}
	return 0;
}

} // namespace

void sort_games(std::vector<Game> &games, SortOrder order, bool reversed)
{
	std::sort(games.begin(), games.end(), [=](const Game &a, const Game &b) {
		const int result = compare(a, b, order, reversed);
		return result != 0 ? result < 0 : compare_names(a, b) < 0;
	});
}

SortOrder next_order(SortOrder order, int step)
{
	constexpr int ORDERS = static_cast<int>(SortOrder::Size) + 1;
	return static_cast<SortOrder>(((static_cast<int>(order) + step) % ORDERS + ORDERS) % ORDERS);
}

std::vector<Game> scan_library(const LibraryRoots &roots)
{
	std::vector<uint8_t> buffer;
	std::vector<Game> games;
	for (const std::string &root : roots.folders)
		scan_folders(root, buffer, games);
	for (const std::string &root : roots.contents) {
		for (const std::string &title : list(root, true)) {
			scan_packages(root + "/" + title, "00007000", GameKind::GameOnDemand, buffer, games);
			scan_packages(root + "/" + title, "000D0000", GameKind::Arcade, buffer, games);
		}
	}
	sort_games(games, SortOrder::Name, false);
	return games;
}

} // namespace x360
