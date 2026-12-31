// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>

#include "core/file.h"

namespace x360 {

struct StorageCheck {
	uint64_t bytes = 0; // written and read back
	uint32_t bad_files = 0; // held now, those of earlier checks included
	bool complete = false; // false if it was stopped, the drive filled up or it went away
};

// Finds a memory that gives back other than what was written. It fills folder with files, reads them back and deletes
// the good ones. The bad ones stay, to keep their blocks from holding anything else, until they read well again.
StorageCheck check_storage(const std::string &folder, uint64_t bytes, const std::atomic<bool> *stop = nullptr,
	LoadFile read_back = load_file);

// Whether a check left bad files in folder. Quick, for when the launcher opens.
bool has_bad_storage(const std::string &folder);

// check_storage on a thread of its own.
class StorageChecker {
public:
	StorageChecker(std::string folder, uint64_t bytes, void (*on_start)() = nullptr);
	// Stops it. Do it before starting a game.
	~StorageChecker();
	StorageChecker(const StorageChecker &) = delete;
	StorageChecker &operator=(const StorageChecker &) = delete;

	// Once it ends; every frame can ask.
	std::optional<StorageCheck> result() const;

private:
	StorageCheck result_;
	std::atomic<bool> done_ = false;
	std::atomic<bool> stop_ = false;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
