// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/frame_times.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "platform/xbox/console.h"
#include "xsdk/present.h"

#ifdef XTREME360_DEV
#include "platform/xbox/memory_map.h"
#endif

namespace x360 {
namespace {

constexpr uint32_t FRAMES_A_REPORT = 600;

} // namespace

std::string FrameTimes::add(float cpu_ms, float gpu_ms)
{
	cpu_total += cpu_ms;
	cpu_worst = std::max(cpu_worst, cpu_ms);
	if (gpu_ms > 0) {
		gpu_total += gpu_ms;
		gpu_worst = std::max(gpu_worst, gpu_ms);
		gpu_frames++;
	}
	if (++frames < FRAMES_A_REPORT)
		return {};
	XsdkPresentStats shown;
	xsdk_present_stats(&shown);
	const uint32_t late = shown.missed - missed;
	const auto memory = read_memory();
	char text[160];
	snprintf(text, sizeof text, "frames: CPU %.2f ms (worst %.2f), GPU %.2f ms (worst %.2f), %u late in %u, %u MB in use",
		static_cast<double>(cpu_total / static_cast<float>(frames)), static_cast<double>(cpu_worst),
		static_cast<double>(gpu_total / static_cast<float>(std::max(gpu_frames, 1u))), static_cast<double>(gpu_worst),
		static_cast<unsigned>(late), static_cast<unsigned>(frames), static_cast<unsigned>(memory ? memory->used >> 20 : 0));
	const uint32_t count = reports + 1;
	*this = {};
	reports = count;
	missed = shown.missed;
#ifdef XTREME360_DEV
	return std::string(text) + "; " + describe_memory();
#else
	return count <= 3 || late ? text : "";
#endif
}

#ifdef XTREME360_DEV
void FrameSteps::mark(const char *step)
{
	const auto now = std::chrono::steady_clock::now();
	if (count_ < STEPS)
		steps_[count_++] = { step, std::chrono::duration<float, std::milli>(now - last_).count() };
	last_ = now;
}

std::string FrameSteps::finish(uint32_t frame)
{
	constexpr float SLOW_MS = 25, WORTH_SAYING_MS = 1;
	XsdkPresentStats shown;
	xsdk_present_stats(&shown);
	const uint32_t missed = shown.missed - std::exchange(missed_, shown.missed);
	const uint32_t heap_us = take_heap_wait();
	float total = 0;
	for (size_t i = 0; i < count_; i++)
		total += steps_[i].ms;
	std::string line;
	if (total > SLOW_MS || missed) {
		char text[64];
		snprintf(text, sizeof text, "slow: frame %u, %u late, %.0f ms, heap %.0f:", static_cast<unsigned>(frame), static_cast<unsigned>(missed),
			static_cast<double>(total), heap_us / 1000.0);
		line = text;
		for (size_t i = 0; i < count_; i++) {
			if (steps_[i].ms < WORTH_SAYING_MS)
				continue;
			snprintf(text, sizeof text, " %s %.1f", steps_[i].name, static_cast<double>(steps_[i].ms));
			line += text;
		}
	}
	count_ = 0;
	return line;
}
#endif

} // namespace x360
