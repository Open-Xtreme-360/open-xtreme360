// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <chrono>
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

#ifdef XTREME360_DEV
// Says which step of a frame held it up, for test builds.
class FrameSteps {
public:
	void mark(const char *step);
	// The frame's end: a line for the log if it took longer than the screen gives it, else empty.
	std::string finish(uint32_t frame);

private:
	static constexpr size_t STEPS = 24;
	struct Step {
		const char *name;
		float ms;
	};
	std::array<Step, STEPS> steps_ = {};
	size_t count_ = 0;
	uint32_t missed_ = 0;
	std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
};
#else
struct FrameSteps {
	void mark(const char *) {}
	std::string finish(uint32_t) { return {}; }
};
#endif

} // namespace x360
