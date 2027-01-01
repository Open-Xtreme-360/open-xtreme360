// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/speed_history.h"

#include <algorithm>

namespace x360 {

void SpeedHistory::follow(uint64_t done, uint32_t speed, float seconds)
{
	constexpr size_t FALL = 5; // seconds for the line to come down in sight
	still_ = done == done_ && count_ >= FALL;
	for (size_t i = 0; still_ && i < FALL; i++)
		still_ = !ago(i);
	if (still_)
		return;
	part_ += seconds;
	if (part_ < 1)
		return;
	// A long frame is still one sample.
	part_ = std::min(part_ - 1, 0.99f);
	const uint32_t sample = done == done_ ? 0 : speed;
	done_ = done;
	samples_[next_] = sample;
	next_ = (next_ + 1) % SECONDS;
	count_ = std::min(count_ + 1, SECONDS);
	peak_ = std::max(peak_, sample);
}

uint32_t SpeedHistory::highest() const { return *std::max_element(samples_.begin(), samples_.end()); }

uint32_t SpeedHistory::average() const
{
	constexpr size_t LAST = 15;
	uint64_t sum = 0, some = 0;
	for (size_t i = 0; i < std::min(count_, LAST); i++) {
		sum += ago(i);
		some += ago(i) > 0;
	}
	return some ? static_cast<uint32_t>(sum / some) : 0;
}

} // namespace x360
