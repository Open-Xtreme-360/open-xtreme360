// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/xbox/resident.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <thread>

#include "core/file.h"
#include "platform/xbox/console.h"
#include "play/network_link.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"

extern "C" const char xtremepad_image[], xtremepad_image_end[], xtremenet_image[], xtremenet_image_end[];

namespace {

constexpr char MODULE[] = "xtremepad.xex";
constexpr char FILE_NAME[] = "game:/xtremepad.xex";
constexpr char NETWORK_MODULE[] = "xtremenet.xex", NETWORK_FILE[] = "game:/xtremenet.xex", NETWORK_LIST[] = "game:/network.list";
constexpr uint32_t PAGE = 4096, IMAGE_MAX = 1024 * 1024;

// Where a plugin keeps it isn't known from outside, so its image is looked through.
void *find_line(const char *module_name, const char *magic)
{
	HANDLE module = 0;
	if (XexGetModuleHandle(module_name, &module) != 0 || !module)
		return nullptr;
	const auto *const entry = reinterpret_cast<const LDR_DATA_TABLE_ENTRY *>(static_cast<uintptr_t>(module));
	const uint32_t size = entry->image_size < IMAGE_MAX ? entry->image_size : IMAGE_MAX;
	for (uint32_t page = 0; page < size; page += PAGE) {
		char *const start = reinterpret_cast<char *>(static_cast<uintptr_t>(entry->image_base + page));
		if (!MmIsAddressValid(start))
			continue;
		for (uint32_t at = 0; at < PAGE; at += 16)
			if (memcmp(start + at, magic, 16) == 0)
				return start + at;
	}
	return nullptr;
}

XtremepadLink *find_link() { return static_cast<XtremepadLink *>(find_line(MODULE, XTREMEPAD_MAGIC)); }

template <typename Condition> bool wait_for(Condition condition, int milliseconds)
{
	for (; !condition(); milliseconds -= 20) {
		if (milliseconds <= 0)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	return true;
}

bool is_loaded(const char *module_name = MODULE)
{
	HANDLE module = 0;
	return XexGetModuleHandle(module_name, &module) == 0 && module;
}

enum { READY = 1, STARTING = 0, FORMAT = 1 };

const char *name_of(const std::string &device_path) { return device_path.c_str() + device_path.find_last_of('\\') + 1; }

ResidentLink *find_plugin(const char *module)
{
	auto *const link = static_cast<ResidentLink *>(find_line(module, "xtreme360 plugin"));
	return link && link->format == FORMAT ? link : nullptr;
}

} // namespace

XtremepadLink *load_resident()
{
	XtremepadLink *link = find_link();
	if (link && link->version == XTREMEPAD_VERSION && link->state == XTREMEPAD_READY && !link->quit)
		return link;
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

ResidentLink *load_resident_plugin(const std::string &device_path)
{
	const char *const name = name_of(device_path);
	ResidentLink *link = find_plugin(name);
	if (link && link->state == READY && !link->quit) {
		link->hold = 0;
		xsdk_log_write("resident: %s was already loaded, for %u s", name, static_cast<unsigned>(link->beats));
		return link;
	}
	if (!stop_resident_plugin(device_path))
		return nullptr;
	if (const std::string error = load_plugin(name, device_path.c_str()); !error.empty()) {
		xsdk_log_write("resident: %s: %s", name, error.c_str());
		return nullptr;
	}
	if (!wait_for([&] { return (link = find_plugin(name)) && link->state != STARTING; }, 3000)) {
		xsdk_log_write("resident: %s loaded, but it doesn't answer", name);
		return nullptr;
	}
	xsdk_log_write("resident: %s, state %u, link at %p", name, static_cast<unsigned>(link->state), static_cast<void *>(link));
	if (link->state == READY)
		return link;
	(void)stop_resident_plugin(device_path);
	return nullptr;
}

bool stop_resident_plugin(const std::string &device_path)
{
	const char *const name = name_of(device_path);
	if (!is_loaded(name))
		return true;
	if (ResidentLink *const link = find_plugin(name))
		link->quit = 1;
	if (wait_for([&] { return !is_loaded(name); }, 8000))
		return true;
	xsdk_log_write("resident: %s doesn't leave", name);
	return false;
}

bool mount_network(const x360::NetworkPlace &place, uint32_t address, const std::string &list, const std::string &kept_folder, uint32_t kept_most)
{
	const std::string folder = own_folder();
	const auto find = [] { return reinterpret_cast<XtremenetLink *>(find_plugin(NETWORK_MODULE)); };
	XtremenetLink *link = find();
	const std::string_view image(xtremenet_image, static_cast<size_t>(xtremenet_image_end - xtremenet_image));
	// The file is as the one that's loaded, so an update's is seen.
	const bool same = x360::load_file(NETWORK_FILE, IMAGE_MAX) == image;
	if (!link || link->version != XTREMENET_VERSION || link->quit || !same) {
		if (!stop_resident_plugin(folder + "\\" + NETWORK_MODULE) || (!same && !x360::save_file(NETWORK_FILE, image))
			|| !load_resident_plugin(folder + "\\" + NETWORK_MODULE) || !(link = find()))
			return false;
	}
	if (!x360::save_file(NETWORK_LIST, list))
		return false;
	link->address = address;
	link->port = place.port;
	snprintf(link->folder, sizeof link->folder, "%s", place.folder.c_str());
	snprintf(link->headers, sizeof link->headers, "%s", place.headers.c_str());
	snprintf(link->list_file, sizeof link->list_file, "%s\\network.list", folder.c_str());
	snprintf(link->log_file, sizeof link->log_file, "%s\\network.log", folder.c_str());
	snprintf(link->kept_folder, sizeof link->kept_folder, "%s", kept_most ? kept_folder.c_str() : "");
	link->kept_most = kept_most;
	(void)remove("game:/network.log");
	std::atomic_thread_fence(std::memory_order_seq_cst);
	const uint32_t asked = link->answered + 1;
	link->asked = asked;
	const bool answered = wait_for([&] { return link->answered == asked; }, 10000);
	xsdk_log_write("network: %s, %u, %u KB kept", answered ? "answered" : "no answer", static_cast<unsigned>(link->result), static_cast<unsigned>(link->cache_kb));
	return answered && link->result == XTREMENET_MOUNTED;
}

void release_network()
{
	auto *const link = reinterpret_cast<XtremenetLink *>(find_plugin(NETWORK_MODULE));
	if (!link || link->result != XTREMENET_MOUNTED)
		return;
	xsdk_log_write("network: %u pieces on the drive, %u read from there", static_cast<unsigned>(link->kept), static_cast<unsigned>(link->drive_reads));
	xsdk_log_write("network: %u reads of %u MB, %u from memory; %u fetches of %u MB in %u ms; longest %u ms, %u slow, %u failed",
		static_cast<unsigned>(link->reads), static_cast<unsigned>(link->read_kb >> 10), static_cast<unsigned>(link->quick_reads), static_cast<unsigned>(link->fetches),
		static_cast<unsigned>(link->fetched_kb >> 10), static_cast<unsigned>(link->fetch_ms), static_cast<unsigned>(link->longest_ms),
		static_cast<unsigned>(link->slow_reads), static_cast<unsigned>(link->failed_reads));
	link->release = 1;
}

void hold_resident_plugin(const std::string &device_path)
{
	ResidentLink *const link = find_plugin(name_of(device_path));
	if (!link)
		return;
	link->hold = 1;
	std::atomic_thread_fence(std::memory_order_seq_cst);
	if (!wait_for([&] { return !link->busy; }, 10000))
		xsdk_log_write("resident: %s is still busy", name_of(device_path));
}

x360::ControllersLink *find_controllers(const std::string &device_path)
{
	ResidentLink *const link = find_plugin(name_of(device_path));
	auto *const controllers = reinterpret_cast<x360::ControllersLink *>(link);
	return link && link->state == READY && !link->quit && controllers->version == x360::CONTROLLERS_VERSION ? controllers : nullptr;
}

void release_resident_plugin(const std::string &device_path)
{
	if (ResidentLink *const link = find_plugin(name_of(device_path)))
		link->hold = 0;
}
