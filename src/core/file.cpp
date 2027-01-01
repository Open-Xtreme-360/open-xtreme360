// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/file.h"

#include <algorithm>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace x360 {
namespace {

constexpr int TRIES = 3;
constexpr int BAD_KEPT_MAX = 16;

bool write_file(const std::string &path, std::string_view text)
{
	FILE *const file = fopen(path.c_str(), "wb");
	if (!file)
		return false;
	const bool written = fwrite(text.data(), 1, text.size(), file) == text.size() && fflush(file) == 0 && fsync(fileno(file)) == 0;
	return fclose(file) == 0 && written;
}

void keep_bad(const std::string &part, const std::string &path)
{
	for (int i = 0; i < BAD_KEPT_MAX; i++) {
		const std::string name = path + ".bad" + std::to_string(i);
		struct stat info;
		if (stat(name.c_str(), &info) != 0 && rename(part.c_str(), name.c_str()) == 0)
			return;
	}
	(void)remove(part.c_str());
}

} // namespace

SaveResult save_file(const std::string &path, std::string_view text, LoadFile read_back)
{
	SaveResult result;
	// Each try has a file of its own while the bad ones still hold their blocks.
	std::vector<std::string> bad;
	for (int i = 0; i < TRIES && !result.saved; i++) {
		const std::string part = path + ".part" + std::to_string(i);
		if (!write_file(part, text)) {
			(void)remove(part.c_str());
			break;
		}
		if (read_back(part, text.size()) != text) {
			bad.push_back(part);
		} else if (rename(part.c_str(), path.c_str()) == 0) {
			result.saved = true;
		} else {
			(void)remove(part.c_str());
			break;
		}
	}
	result.damaged = !bad.empty();
	for (const std::string &part : bad)
		keep_bad(part, path);
	return result;
}

bool seek_to(int file, uint64_t at)
{
	constexpr uint64_t STEP = 1 << 30;
	if (lseek(file, 0, SEEK_SET) != 0)
		return false;
	// Past 2 GB what it returns is negative, and only -1 is an error.
	for (; at; at -= std::min(at, STEP)) {
		if (lseek(file, static_cast<off_t>(std::min(at, STEP)), SEEK_CUR) == -1)
			return false;
	}
	return true;
}

std::string load_file(const std::string &path, size_t bytes_max)
{
	FILE *const file = fopen(path.c_str(), "rb");
	if (!file)
		return {};
	std::string text;
	char buffer[16 * 1024];
	size_t count;
	while (text.size() <= bytes_max && (count = fread(buffer, 1, sizeof buffer, file)) > 0)
		text.append(buffer, count);
	fclose(file);
	return text.size() <= bytes_max ? text : std::string();
}

} // namespace x360
