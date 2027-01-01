// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

#include "core/network_list.h"
#include "pad/controllers_link.h"
#include "pad/link.h"

// The resident plugin (plugin/), which the launcher carries inside, keeps beside itself and loads: it goes on after this
// title ends. Takes up to some seconds, so not on the thread that draws. Null if it couldn't be loaded, which is logged.
XtremepadLink *load_resident();

// What every resident plug-in of docs/plugins.md has at the start of a 16-byte line of its memory, and the launcher finds.
struct ResidentLink {
	char magic[16]; // "xtreme360 plugin"
	uint32_t format; // 1
	volatile uint32_t state; // 0 starting, 1 ready, 2 doesn't work on this console, 3 about to unload
	volatile uint32_t quit;  // the launcher's: to put everything back and unload
	volatile uint32_t beats; // one more each second
	volatile uint32_t hold;  // the launcher's: about to start another title, so begin nothing that it would get in the way of
	volatile uint32_t busy;  // in the middle of that, so the title has to wait
};
// Loads the file, or finds it loaded from before this title. Null if it couldn't be or doesn't work here, which is logged.
// Both take up to some seconds.
ResidentLink *load_resident_plugin(const std::string &device_path);
// False if it doesn't leave.
bool stop_resident_plugin(const std::string &device_path);

// Before another title starts or this one ends: waits for what the plug-in is in the middle of.
void hold_resident_plugin(const std::string &device_path);
// The controllers plug-in's driver. Null if it isn't loaded, or is of a version the launcher can't map with.
x360::ControllersLink *find_controllers(const std::string &device_path);
// Has the plug-in that plays games from a server, which the launcher carries too, show the files of a list at
// XTREMENET_DEVICE, and keep what comes of them in a folder. Takes some seconds at most. False if it can't, which is logged.
bool mount_network(const x360::NetworkPlace &place, uint32_t address, const std::string &list, const std::string &kept_folder, uint32_t kept_most);
// The game ended: gives its memory back.
void release_network();
// That title didn't start.
void release_resident_plugin(const std::string &device_path);
