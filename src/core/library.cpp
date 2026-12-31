// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/library.h"

#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <memory>
#include <strings.h>
#include <sys/stat.h>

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
			games.push_back({ GameKind::Folder, xex->title_id, xex->disc, xex->disc_count, name, path });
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
		games.push_back({ kind, package->title_id, package->disc, package->disc_count, name.empty() ? file : name, path });
	}
}

} // namespace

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
	std::sort(games.begin(), games.end(), [](const Game &a, const Game &b) {
		const int order = strcasecmp(a.name.c_str(), b.name.c_str());
		return order != 0 ? order < 0 : a.disc != b.disc ? a.disc < b.disc : a.path < b.path;
	});
	return games;
}

} // namespace x360
