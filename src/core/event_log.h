// SPDX-License-Identifier: GPL-3.0-or-later
// What happened, a line for each thing, in plain words and with its time, for who reports a bug. It goes on from one start to
// the next, so that the one that went wrong is still there.
#pragma once
#include <mutex>
#include <string>
#include <string_view>

namespace x360 {

// Anything that says where someone is, such as an address on the network, becomes "(address)".
std::string without_addresses(std::string_view text);

// For any thread. Each line is on the disk when the call returns, as the console may stop right after it.
class EventLog {
public:
	static constexpr size_t BYTES_MAX = 64 * 1024; // then the oldest half goes
	static constexpr int DAYS = 2;                 // and what's older than these, each time it begins

	explicit EventLog(std::string path) : path_(std::move(path)) {}
	// Says too whether the last time ended with no goodbye, and the last thing there was then.
	void begin(std::string_view what);
	void add(std::string_view what) { write("", what); }
	// The last one before another title, or before the console is turned off.
	void end(std::string_view what) { write("END", what); }

private:
	void write(const char *kind, std::string_view what);

	const std::string path_;
	std::mutex mutex_;
	size_t bytes_ = 0;
};

} // namespace x360
