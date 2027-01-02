// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/kept_file.h"
#include "core/library.h"
#include "core/saved_library.h"

namespace x360 {

inline constexpr size_t KEPT_BYTES_MAX = 64 * 1024; // of each, but for the library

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
	// Anything else that touches a disk, a line of the log included. Done in order, and before the worker goes.
	void post(std::function<void()> job);
	// Another file of the user's, as save_kept() does; of several to one path, only the newest.
	void save_text(std::string path, std::string text, Rewrite rewrite = nullptr);
	// Adds up what a game takes, as game_bytes() does. Only the newest is measured if several wait.
	void measure(Game game, bool installed);
	// The game's path and its size, 0 if it couldn't be read, once.
	std::optional<std::pair<std::string, uint64_t>> take_measure();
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
	std::map<std::string, std::pair<std::string, Rewrite>> texts_;
	std::vector<std::function<void()>> jobs_;
	std::optional<std::pair<Game, bool>> to_measure_;
	std::optional<std::pair<std::string, uint64_t>> measured_;
	std::vector<Game> found_;
	std::atomic<bool> ready_ = false;
	std::atomic<bool> damaged_ = false;
	std::atomic<bool> stop_ = false;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
