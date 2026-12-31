// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/xbox/resident.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <string_view>
#include <thread>

#include "core/file.h"
#include "platform/xbox/console.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"

extern "C" const char xtremepad_image[], xtremepad_image_end[];

namespace {

constexpr char MODULE[] = "xtremepad.xex";
constexpr char FILE_NAME[] = "game:/xtremepad.xex";
constexpr uint32_t PAGE = 4096, IMAGE_MAX = 1024 * 1024;

// Where the plugin keeps it isn't known from outside, so its image is looked through.
XtremepadLink *find_link()
{
	HANDLE module = 0;
	if (XexGetModuleHandle(MODULE, &module) != 0 || !module)
		return nullptr;
	const auto *const entry = reinterpret_cast<const LDR_DATA_TABLE_ENTRY *>(static_cast<uintptr_t>(module));
	const uint32_t size = entry->image_size < IMAGE_MAX ? entry->image_size : IMAGE_MAX;
	for (uint32_t page = 0; page < size; page += PAGE) {
		const auto *const start = reinterpret_cast<const char *>(static_cast<uintptr_t>(entry->image_base + page));
		if (!MmIsAddressValid(start))
			continue;
		for (uint32_t at = 0; at < PAGE; at += 16)
			if (memcmp(start + at, XTREMEPAD_MAGIC, 16) == 0)
				return reinterpret_cast<XtremepadLink *>(const_cast<char *>(start + at));
	}
	return nullptr;
}

template <typename Condition> bool wait_for(Condition condition, int milliseconds)
{
	for (; !condition(); milliseconds -= 20) {
		if (milliseconds <= 0)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	return true;
}

bool is_loaded()
{
	HANDLE module = 0;
	return XexGetModuleHandle(MODULE, &module) == 0 && module;
}

} // namespace

XtremepadLink *load_resident()
{
	XtremepadLink *link = find_link();
	if (link && link->version == XTREMEPAD_VERSION && link->state == XTREMEPAD_READY && !link->quit) {
		link->hold = 0;
		return link;
	}
	if (is_loaded()) {
		xsdk_log_write("resident: replacing version %u", link ? static_cast<unsigned>(link->version) : 0u);
		if (link)
			link->quit = 1;
		if (!link || !wait_for([] { return !is_loaded(); }, 5000)) {
			xsdk_log_write("resident: the one that's loaded doesn't leave");
			return nullptr;
		}
	}
	const std::string_view image(xtremepad_image, static_cast<size_t>(xtremepad_image_end - xtremepad_image));
	if (x360::load_file(FILE_NAME, IMAGE_MAX) != image && !x360::save_file(FILE_NAME, image)) {
		xsdk_log_write("resident: saving it failed");
		return nullptr;
	}
	if (const std::string error = load_plugin(MODULE, (own_folder() + "\\" + MODULE).c_str()); !error.empty()) {
		xsdk_log_write("resident: %s", error.c_str());
		return nullptr;
	}
	if (!wait_for([&] { return (link = find_link()) && link->state != XTREMEPAD_STARTING; }, 3000)) {
		xsdk_log_write("resident: loaded, but it doesn't answer");
		return nullptr;
	}
	xsdk_log_write("resident: version %u, state %u, link at %p", static_cast<unsigned>(link->version), static_cast<unsigned>(link->state),
		static_cast<void *>(link));
	return link->state == XTREMEPAD_READY ? link : nullptr;
}

void hold_resident(XtremepadLink *link)
{
	if (!link)
		return;
	link->hold = 1;
	std::atomic_thread_fence(std::memory_order_seq_cst);
	if (!wait_for([&] { return !link->busy; }, 10000))
		xsdk_log_write("resident: the USB ports are still busy");
}
