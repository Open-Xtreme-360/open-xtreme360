// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/library.h"
#include "core/saved_library.h"

namespace x360 {

// Scans for games and saves the library on a thread of its own, so the one that draws never waits for a disk. That one
// owns the library: it takes what a scan found, merges it and hands a copy back to be saved.
class LibraryWorker {
public:
	// file is library.json. on_start, if any, runs first on the new thread, to place it on a processor of its own.
	explicit LibraryWorker(std::string file, void (*on_start)() = nullptr);
	// Drops a scan that's still running, but waits for the last save. Do it before starting a game.
	~LibraryWorker();
	LibraryWorker(const LibraryWorker &) = delete;
	LibraryWorker &operator=(const LibraryWorker &) = delete;

	void scan(LibraryRoots roots);
	// Only the newest is saved if several wait, and a file that already says the same isn't written again.
	void save(SavedLibrary library);
	// Once for each scan that ended. Costs next to nothing while there's none, so every frame can ask.
	std::optional<std::vector<Game>> take_scan();
	// Whether a save read back wrong, so the memory it's on is failing.
	bool damaged() const { return damaged_.load(std::memory_order_relaxed); }

private:
	void run(void (*on_start)());

	const std::string file_;
	std::mutex mutex_;
	std::condition_variable wake_;
	std::optional<LibraryRoots> to_scan_;
	std::optional<SavedLibrary> to_save_;
	std::vector<Game> found_;
	std::atomic<bool> ready_ = false;
	std::atomic<bool> damaged_ = false;
	std::atomic<bool> stop_ = false;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
