// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/network_kept.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

#include "core/file.h"
#include "core/files.h"
#include "play/network_link.h"

namespace x360 {
namespace {

constexpr uint64_t SPARE_BYTES = 2ull * 1024 * 1024 * 1024; // left for games' own things
constexpr char STAMP[] = "/stamp";
constexpr size_t STAMP_MAX = 256;

bool good(const std::string &id)
{
	return !id.empty() && id.size() <= 32 && std::all_of(id.begin(), id.end(), [](char c) { return isalnum(static_cast<unsigned char>(c)); });
}

} // namespace

void forget_network_game(const std::string &root, const std::string &id)
{
	if (!good(id))
		return;
	const std::string folder = root + "/" + id;
	// The stamp last, so that one that's cut short is still known.
	for (const FileEntry &file : list_entries(folder)) {
		if (!file.folder && "/" + file.name != STAMP)
			(void)remove((folder + "/" + file.name).c_str());
	}
	(void)remove((folder + STAMP).c_str());
	(void)rmdir(folder.c_str());
}

uint32_t make_network_room(const std::string &root, const std::string &id, const std::string &stamp, uint64_t blocks,
	const std::function<uint64_t()> &free_bytes)
{
	if (!good(id))
		return 0;
	const std::string folder = root + "/" + id;
	if (load_file(folder + STAMP, STAMP_MAX) != stamp)
		forget_network_game(root, id);
	(void)mkdir(root.c_str(), 0777);
	(void)mkdir(folder.c_str(), 0777);
	// Written each time, as its date is when the game was last played.
	if (!save_file(folder + STAMP, stamp))
		return 0;
	uint64_t here = 0;
	for (const FileEntry &file : list_entries(folder))
		here += file.bytes;
	// A little more than all of it, as a piece that went bad is written again.
	const uint64_t wanted = (blocks + blocks / 32 + 16) * XTREMENET_BLOCK;
	const auto room = [&] {
		const uint64_t free = free_bytes();
		return here + (free > SPARE_BYTES ? free - SPARE_BYTES : 0);
	};
	while (room() < wanted) {
		std::string oldest;
		time_t when = 0;
		for (const FileEntry &other : list_entries(root)) {
			struct stat about = {};
			if (!other.folder || other.name == id || !good(other.name))
				continue;
			(void)stat((root + "/" + other.name + STAMP).c_str(), &about);
			if (oldest.empty() || about.st_mtime < when) {
				oldest = other.name;
				when = about.st_mtime;
			}
		}
		if (oldest.empty())
			break;
		forget_network_game(root, oldest);
		struct stat still = {};
		if (stat((root + "/" + oldest).c_str(), &still) == 0)
			break;
	}
	return static_cast<uint32_t>(std::min(room(), wanted) / XTREMENET_BLOCK);
}

} // namespace x360
