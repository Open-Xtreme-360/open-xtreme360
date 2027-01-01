// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/frame_times.h"

#include <algorithm>
#include <cstdio>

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

} // namespace x360
