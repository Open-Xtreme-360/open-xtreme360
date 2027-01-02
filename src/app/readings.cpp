// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/readings.h"

#include "core/file.h"

namespace x360 {

const std::string &hard_drive()
{
#ifdef XTREME360_DEV
	static const std::string other = load_file("game:/dev-root", 300), root = other.empty() ? "hdd:/" : other;
#else
	static const std::string root = "hdd:/";
#endif
	return root;
}

Readings read_console(bool internal_memory, bool system_partition)
{
	// Past this a USB drive is taken for a hard disk.
	constexpr uint64_t DISK_BYTES = 200'000'000'000;
	Readings readings;
	const auto add = [&](Drive::Kind kind, int number, const char *root, const char *device) {
		bool unreadable = false;
		const auto space = read_space(device, kind == Drive::Usb ? &unreadable : nullptr);
		if (unreadable)
			readings.drives.push_back({ kind, number, root, 0, 0, true });
		if (!space)
			return;
		if (kind == Drive::Usb && space->total >= DISK_BYTES)
			kind = Drive::External;
		readings.drives.push_back({ kind, number, root, space->total, space->free });
	};
	if (internal_memory)
		add(Drive::Internal, 0, "xtmu:/", "\\??\\xtmu:\\");
	add(Drive::HardDrive, 0, hard_drive().c_str(), "\\Device\\Harddisk0\\Partition1\\");
	add(Drive::Usb, 1, "usb0:/", "\\Device\\Mass0\\");
	add(Drive::Usb, 2, "usb1:/", "\\Device\\Mass1\\");
	add(Drive::Usb, 3, "usb2:/", "\\Device\\Mass2\\");
	if (system_partition)
		add(Drive::System, 0, "xtflash:/", "\\??\\xtflash:\\");
	if (const auto heat = read_temperatures())
		readings.heat = Heat{ heat->cpu, heat->gpu, heat->memory };
	readings.memory = read_memory();
	return readings;
}

} // namespace x360
