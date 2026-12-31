// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/storage_check.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace x360 {
namespace {

// Small, so that a bad block takes little with it.
constexpr size_t FILE_BYTES = 256 * 1024;
// Past these the memory is beyond help, and there's nothing more to learn from it.
constexpr size_t BAD_FILES_MAX = 64;
constexpr int READS_TO_CLEAR = 3;
constexpr char NEW_SUFFIX[] = ".new";
constexpr char BAD_SUFFIX[] = ".bad";

struct CloseDirectory {
	void operator()(DIR *directory) const { closedir(directory); }
};

// The numbers of the files with this suffix. Each number also seeds what its file holds.
std::vector<uint32_t> list(const std::string &folder, std::string_view suffix)
{
	std::vector<uint32_t> numbers;
	const std::unique_ptr<DIR, CloseDirectory> directory(opendir(folder.c_str()));
	while (const dirent *const entry = directory ? readdir(directory.get()) : nullptr) {
		char *end = nullptr;
		const unsigned long number = strtoul(entry->d_name, &end, 10);
		if (end != entry->d_name && suffix == end)
			numbers.push_back(static_cast<uint32_t>(number));
	}
	return numbers;
}

std::string name(const std::string &folder, uint32_t number, const char *suffix)
{
	return folder + "/" + std::to_string(number) + suffix;
}

// Noise, as a memory that swaps one block for another would pass with a plain pattern.
void fill(std::string &data, uint32_t number)
{
	uint64_t state = number;
	for (size_t i = 0; i < data.size(); i += sizeof state) {
		state += 0x9E3779B97F4A7C15;
		uint64_t word = state;
		word = (word ^ word >> 30) * 0xBF58476D1CE4E5B9;
		word = (word ^ word >> 27) * 0x94D049BB133111EB;
		word ^= word >> 31;
		memcpy(&data[i], &word, sizeof word);
	}
}

bool write_new(const std::string &path, const std::string &data)
{
	FILE *const file = fopen(path.c_str(), "wb");
	if (!file)
		return false;
	setvbuf(file, nullptr, _IONBF, 0);
	const bool written = fwrite(data.data(), 1, data.size(), file) == data.size() && fsync(fileno(file)) == 0;
	return fclose(file) == 0 && written;
}

} // namespace

StorageCheck check_storage(const std::string &folder, uint64_t bytes, const std::atomic<bool> *stop, LoadFile read_back)
{
	StorageCheck check;
	const auto stopped = [stop] { return stop && stop->load(std::memory_order_relaxed); };
	struct stat info;
	if (mkdir(folder.c_str(), 0777) != 0 && (stat(folder.c_str(), &info) != 0 || !S_ISDIR(info.st_mode)))
		return check;
	// What a check that was cut short left behind.
	for (const uint32_t number : list(folder, NEW_SUFFIX))
		(void)remove(name(folder, number, NEW_SUFFIX).c_str());

	std::string data(FILE_BYTES, '\0');
	const auto reads_well = [&](const std::string &path) { return read_back(path, FILE_BYTES) == data; };

	std::vector<uint32_t> bad = list(folder, BAD_SUFFIX);
	uint32_t next = bad.empty() ? 0 : *std::max_element(bad.begin(), bad.end()) + 1;
	std::erase_if(bad, [&](uint32_t number) {
		const std::string path = name(folder, number, BAD_SUFFIX);
		fill(data, number);
		for (int i = 0; i < READS_TO_CLEAR; i++) {
			if (stopped() || !reads_well(path))
				return false;
		}
		return remove(path.c_str()) == 0;
	});

	// All are written before the first is read, so that the reads come from the memory and not from a cache.
	std::vector<uint32_t> written;
	bool full = false;
	for (uint64_t size = 0; size < bytes && !full && !stopped(); size += FILE_BYTES) {
		fill(data, next);
		full = !write_new(name(folder, next, NEW_SUFFIX), data);
		written.push_back(next++);
	}
	if (full) {
		(void)remove(name(folder, written.back(), NEW_SUFFIX).c_str());
		written.pop_back();
	}
	bool gone = false;
	for (const uint32_t number : written) {
		const std::string path = name(folder, number, NEW_SUFFIX);
		fill(data, number);
		// One bad read isn't enough: the second says it wasn't the cable or a passing fault.
		const bool good = stopped() || gone || reads_well(path) || reads_well(path);
		if (good) {
			(void)remove(path.c_str());
		} else if (stat(path.c_str(), &info) != 0) {
			gone = true;
		} else if (bad.size() < BAD_FILES_MAX && rename(path.c_str(), name(folder, number, BAD_SUFFIX).c_str()) == 0) {
			bad.push_back(number);
		}
		if (!stopped() && !gone)
			check.bytes += FILE_BYTES;
	}
	check.bad_files = static_cast<uint32_t>(bad.size());
	check.complete = !full && !gone && !stopped();
	if (bad.empty())
		(void)rmdir(folder.c_str());
	return check;
}

bool has_bad_storage(const std::string &folder) { return !list(folder, BAD_SUFFIX).empty(); }

StorageChecker::StorageChecker(std::string folder, uint64_t bytes, void (*on_start)())
	: thread_([this, folder = std::move(folder), bytes, on_start] {
		if (on_start)
			on_start();
		result_ = check_storage(folder, bytes, &stop_);
		done_.store(true, std::memory_order_release);
	})
{
}

StorageChecker::~StorageChecker()
{
	stop_.store(true, std::memory_order_relaxed);
	thread_.join();
}

std::optional<StorageCheck> StorageChecker::result() const
{
	if (!done_.load(std::memory_order_acquire))
		return std::nullopt;
	return result_;
}

} // namespace x360
