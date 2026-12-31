// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>

// What the launcher needs from the console beyond xsdk's own calls. Each logs why it failed.

struct Temperatures {
	float cpu, gpu, memory, board; // Celsius
};

// Nothing if the reply isn't plausible, so a wrong value never shows.
std::optional<Temperatures> read_temperatures();

// Ends this title and starts the .xex. Returns only if it failed, with the reason.
std::string launch_xex(const std::string &path);

// Mounts a package on hdd: and starts its default.xex. Returns only if it failed, with the reason.
std::string launch_package(const std::string &path);

// Loads a plugin on the hard drive, which stays after this title ends. Empty if it loaded, else the reason.
std::string load_plugin(const char *file_name, const char *device_path);
