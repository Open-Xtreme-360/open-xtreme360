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

void LibraryWorker::post(std::function<void()> job)
{
	{
		const std::lock_guard lock(mutex_);
		jobs_.push_back(std::move(job));
	}
	wake_.notify_one();
}

void LibraryWorker::save_text(std::string path, std::string text, Rewrite rewrite)
{
	{
		const std::lock_guard lock(mutex_);
		texts_[std::move(path)] = { std::move(text), rewrite };
	}
	wake_.notify_one();
}

void LibraryWorker::measure(Game game, bool installed)
{
	{
		const std::lock_guard lock(mutex_);
		to_measure_.emplace(std::move(game), installed);
	}
	wake_.notify_one();
}

std::optional<std::pair<std::string, uint64_t>> LibraryWorker::take_measure()
{
	const std::lock_guard lock(mutex_);
	return std::exchange(measured_, std::nullopt);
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
		wake_.wait(lock, [this] { return stop_ || to_save_ || to_scan_ || !jobs_.empty() || !texts_.empty() || to_measure_; });
		if (!jobs_.empty()) {
			const std::vector<std::function<void()>> jobs = std::exchange(jobs_, {});
			lock.unlock();
			for (const std::function<void()> &job : jobs)
				job();
			lock.lock();
		} else if (to_save_) {
			const SavedLibrary library = *std::exchange(to_save_, std::nullopt);
			lock.unlock();
			const std::string text = write_library(library);
			if (!text.empty() && save_kept(file_, text, LIBRARY_BYTES_MAX, [](const std::string &kept) { return write_library(parse_library(kept)); }).damaged)
				damaged_.store(true, std::memory_order_relaxed);
			lock.lock();
		} else if (!texts_.empty()) {
			const auto text = texts_.extract(texts_.begin());
			lock.unlock();
			if (save_kept(text.key(), text.mapped().first, KEPT_BYTES_MAX, text.mapped().second).damaged)
				damaged_.store(true, std::memory_order_relaxed);
			lock.lock();
		} else if (stop_) {
			return;
		} else if (to_measure_) {
			const auto [game, installed] = *std::exchange(to_measure_, std::nullopt);
			lock.unlock();
			const uint64_t bytes = game_bytes(game, installed, &stop_);
			lock.lock();
			if (!stop_)
				measured_.emplace(game.path, bytes);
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
