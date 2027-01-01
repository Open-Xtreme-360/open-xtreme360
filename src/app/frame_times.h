// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace x360 {

// What the CPU and the GPU spent on each frame since the last report, without the waits between frames.
struct FrameTimes {
	float cpu_total = 0, cpu_worst = 0, gpu_total = 0, gpu_worst = 0;
	uint32_t frames = 0, gpu_frames = 0, missed = 0;

	uint32_t reports = 0;

	// What to log once every FRAMES_A_REPORT, else empty: the first few, then only what went wrong.
	std::string add(float cpu_ms, float gpu_ms);
};

} // namespace x360
