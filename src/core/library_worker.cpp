// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/library_worker.h"

#include <utility>

#include "core/file.h"

namespace x360 {

LibraryWorker::LibraryWorker(std::string file, void (*on_start)())
	: file_(std::move(file)), thread_([this, on_start] { run(on_start); })
{
}

LibraryWorker::~LibraryWorker()
{
	{
		const std::lock_guard lock(mutex_);
		stop_.store(true, std::memory_order_relaxed);
	}
	wake_.notify_one();
	thread_.join();
}

void LibraryWorker::scan(LibraryRoots roots)
{
	{
		const std::lock_guard lock(mutex_);
		to_scan_ = std::move(roots);
	}
	wake_.notify_one();
}

void LibraryWorker::save(SavedLibrary library)
{
	{
		const std::lock_guard lock(mutex_);
		to_save_ = std::move(library);
	}
	wake_.notify_one();
}

std::optional<std::vector<Game>> LibraryWorker::take_scan()
{
	if (!ready_.load(std::memory_order_acquire))
		return std::nullopt;
	const std::lock_guard lock(mutex_);
	ready_.store(false, std::memory_order_relaxed);
	return std::exchange(found_, {});
}

void LibraryWorker::run(void (*on_start)())
{
	if (on_start)
		on_start();
	std::unique_lock lock(mutex_);
	for (;;) {
		wake_.wait(lock, [this] { return stop_ || to_save_ || to_scan_; });
		if (to_save_) {
			const SavedLibrary library = *std::exchange(to_save_, std::nullopt);
			lock.unlock();
			const std::string text = write_library(library);
			if (!text.empty() && text != load_file(file_, LIBRARY_BYTES_MAX) && save_file(file_, text).damaged)
				damaged_.store(true, std::memory_order_relaxed);
			lock.lock();
		} else if (stop_) {
			return;
		} else {
			const LibraryRoots roots = *std::exchange(to_scan_, std::nullopt);
			lock.unlock();
			std::vector<Game> games = scan_library(roots, &stop_);
			lock.lock();
			// A scan cut short would make the games it didn't reach look deleted.
			if (!stop_) {
				found_ = std::move(games);
				ready_.store(true, std::memory_order_release);
			}
		}
	}
}

} // namespace x360
