// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <mutex>
#include <optional>
#include <utility>

namespace x360 {

// Hands the newest value from one thread to another. Asking costs next to nothing while there's none.
template <typename Value> class Mailbox {
public:
	void put(Value value)
	{
		const std::lock_guard lock(mutex_);
		value_ = std::move(value);
		full_.store(true, std::memory_order_release);
	}
	std::optional<Value> take()
	{
		if (!full_.load(std::memory_order_acquire))
			return std::nullopt;
		const std::lock_guard lock(mutex_);
		full_.store(false, std::memory_order_relaxed);
		return std::exchange(value_, std::nullopt);
	}

private:
	std::mutex mutex_;
	std::optional<Value> value_;
	std::atomic<bool> full_ = false;
};

} // namespace x360
