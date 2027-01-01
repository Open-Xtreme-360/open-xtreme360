// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>

namespace x360 {

// Asks a public time server what time it is, once, on a thread of its own.
class InternetClock {
public:
	// set_time gets the seconds since 1970, on that thread.
	InternetClock(std::function<void(int64_t)> set_time, std::function<void()> on_thread);
	~InternetClock(); // gives up
	InternetClock(const InternetClock &) = delete;
	InternetClock &operator=(const InternetClock &) = delete;

	// Whether it's over, with an answer or without.
	bool done() const { return done_.load(std::memory_order_acquire); }

private:
	void run(const std::function<void(int64_t)> &set_time);

	std::atomic<bool> stop_ = false, done_ = false;
	std::thread thread_; // last, as it uses the above
};

} // namespace x360
