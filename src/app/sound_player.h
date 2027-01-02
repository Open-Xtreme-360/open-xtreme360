// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <thread>

#include "core/sounds.h"

namespace x360 {

// Plays the screens' sounds on a thread of its own. It has the console's audio while it lives, so it goes before another title comes.
class SoundPlayer {
public:
	explicit SoundPlayer(uint32_t on_thread);
	~SoundPlayer();
	SoundPlayer(const SoundPlayer &) = delete;
	SoundPlayer &operator=(const SoundPlayer &) = delete;

	void play(Sound sound, SoundStyle style)
	{
		style_.store(style, std::memory_order_relaxed);
		asked_.fetch_or(1u << static_cast<unsigned>(sound), std::memory_order_release);
	}

private:
	void run();

	uint32_t on_thread_;
	std::atomic<uint32_t> asked_ = 0; // a bit for each
	std::atomic<SoundStyle> style_ = SoundStyle::Off;
	std::atomic<bool> closing_ = false;
	bool open_ = false;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
