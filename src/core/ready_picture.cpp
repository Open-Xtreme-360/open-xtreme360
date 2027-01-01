// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/ready_picture.h"

#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/file.h"

namespace x360 {
namespace {

// Another number here and all are made again: for when make_cover(), make_wide() or compress() change what they make.
constexpr uint32_t RECIPE = 1;

struct Header {
	uint32_t magic = 0x58505231; // XPR1
	uint32_t recipe = RECIPE;
	uint64_t mark = 0;
	uint64_t sum = 0;
};

uint64_t mix(uint64_t hash, uint64_t value)
{
	hash = (hash ^ value) * 0x9E3779B97F4A7C15;
	return hash ^ hash >> 29;
}

size_t words_of(Art art, int level)
{
	const ArtSize size = size_of(art);
	return static_cast<size_t>((size.width >> level) / 4) * static_cast<size_t>((size.height >> level) / 4) * 4;
}

uint64_t sum_of(const Levels &levels)
{
	uint64_t sum = 1;
	for (const std::vector<uint16_t> &level : levels) {
		// Each block is 8 bytes.
		for (size_t i = 0; i + 4 <= level.size(); i += 4) {
			uint64_t block;
			memcpy(&block, &level[i], sizeof block);
			sum = mix(sum, block);
		}
	}
	return sum;
}

bool read_whole(int file, void *to, size_t bytes)
{
	char *at = static_cast<char *>(to);
	while (bytes) {
		const ssize_t count = read(file, at, bytes);
		if (count <= 0)
			return false;
		at += count;
		bytes -= static_cast<size_t>(count);
	}
	return true;
}

Levels read_levels(int file, Art art, uint64_t &mark)
{
	Header header;
	if (!read_whole(file, &header, sizeof header) || header.magic != Header().magic || header.recipe != RECIPE)
		return {};
	Levels levels(static_cast<size_t>(size_of(art).levels));
	for (size_t i = 0; i < levels.size(); i++) {
		levels[i].resize(words_of(art, static_cast<int>(i)));
		if (!read_whole(file, levels[i].data(), levels[i].size() * sizeof(uint16_t)))
			return {};
	}
	mark = header.mark;
	return sum_of(levels) == header.sum ? levels : Levels();
}

} // namespace

uint64_t image_mark(const std::string &path)
{
	struct stat info;
	constexpr off_t AURORA_EMPTY = 2048;
	if (stat(path.c_str(), &info) != 0 || info.st_size <= (path.ends_with(".asset") ? AURORA_EMPTY : 0))
		return 0;
	uint64_t mark = mix(static_cast<uint64_t>(info.st_size), static_cast<uint64_t>(info.st_mtime));
	for (const char c : path)
		mark = mix(mark, static_cast<uint8_t>(c));
	return mark ? mark : 1;
}

Levels load_ready(const std::string &path, Art art, uint64_t &mark)
{
	mark = 0;
	struct stat info;
	if (stat(path.c_str(), &info) != 0)
		return {};
	const int file = open(path.c_str(), O_RDONLY);
	if (file < 0)
		return {};
	Levels levels = read_levels(file, art, mark);
	(void)close(file);
	return levels;
}

bool save_ready(const std::string &path, Art art, uint64_t mark, const Levels &levels)
{
	if (!mark || levels.size() != static_cast<size_t>(size_of(art).levels))
		return false;
	Header header;
	header.mark = mark;
	header.sum = sum_of(levels);
	std::string file(reinterpret_cast<const char *>(&header), sizeof header);
	for (const std::vector<uint16_t> &level : levels)
		file.append(reinterpret_cast<const char *>(level.data()), level.size() * sizeof(uint16_t));
	return save_file(path, file).saved;
}

} // namespace x360
