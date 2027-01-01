// SPDX-License-Identifier: GPL-3.0-or-later
// How fast the downloads went in the last two minutes, a sample each second.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace x360 {

class SpeedHistory {
public:
	static constexpr size_t SECONDS = 120;

	// Once a frame, with what has come of the one that's running. None of it lately is no speed, whatever the last one was, and
	// after some seconds of that it stays still until more comes.
	void follow(uint64_t done, uint32_t speed, float seconds);
	void clear() { *this = {}; }

	size_t size() const { return count_; }
	// The last one is 0 seconds ago.
	uint32_t ago(size_t seconds) const { return samples_[(next_ + SECONDS - 1 - seconds) % SECONDS]; }
	uint32_t now() const { return count_ ? ago(0) : 0; }
	uint32_t peak() const { return peak_; }    // since it was clear
	uint32_t highest() const;                  // of those kept
	uint32_t average() const;                  // of the last ones that had any speed, for the time that's left
	bool still() const { return still_; }
	float part() const { return part_; }       // of the second that's going by

private:
	std::array<uint32_t, SECONDS> samples_ = {};
	size_t next_ = 0, count_ = 0;
	uint32_t peak_ = 0;
	uint64_t done_ = 0;
	float part_ = 0;
	bool still_ = false;
};

} // namespace x360
