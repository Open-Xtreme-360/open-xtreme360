// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/files.h"

// What the launcher needs from the console beyond xsdk's own calls. Each logs why it failed.

struct Temperatures {
	float cpu, gpu, memory, board; // Celsius
};

// Nothing if the reply isn't plausible, so a wrong value never shows.
std::optional<Temperatures> read_temperatures();

// Both fans, in percent; 0 gives them back to the console's own control. It stays so after the launcher ends.
void set_fan(int percent);

enum class Disc { Unknown, None, Inside, Open }; // Open while the tray moves too

// Whether there's a disc in the drive. To be asked for over and over, always by the same thread: it only looks inside
// after the tray closes, as that takes seconds.
Disc read_disc();

struct Space {
	uint64_t total, free;
};
// Of a drive's root, as the kernel names it: \\Device\\Mass0\\. Nothing if the drive isn't there, which isn't logged.
// unreadable tells a drive that's there in a format the console doesn't read.
std::optional<Space> read_space(const char *root, bool *unreadable = nullptr);

// Names the internal memory xtmu: for the file calls. False if this console has none.
bool mount_internal_memory();
// Names the console's own system files xtflash:, only to look at.
bool mount_system_partition();

// The device folder this title runs from, without a closing backslash.
std::string own_folder();

// Where a file of the game that's played from a server is, once it's mounted (resident.h).
std::string network_path(const std::string &path);

// Ends this title and starts the .xex. Returns only if it failed, with the reason. With return_here the .xex gets this
// title's path as its launch data, which only our own apps expect.
std::string launch_xex(const std::string &path, bool return_here = false);
// The same, with this as its launch data.
std::string launch_plugin(const std::string &path, const std::string &data);

// Mounts a package on hdd:, usb:, or net:, which is the server's, and starts its default.xex. Returns only if it failed, with the reason.
std::string launch_package(const std::string &path, bool return_here = false);

struct Profile {
	uint64_t id;
	std::string name;
	uint32_t user; // the controller it's on, for one signed in
};
// Those saved on the console, signed in or not. Reads the disks.
std::vector<Profile> list_profiles();
// Signs a profile in on a controller, the first if it isn't said, with no dialog. One that's on another goes to this one. False
// if the console refused.
bool sign_in(uint64_t profile, uint32_t user = 0);
// The first one signed in; nothing if no one is.
std::optional<Profile> signed_in();
struct PlayedTitle {
	uint32_t id, achievements, unlocked;
};
// What the profile signed in on a controller has played, and its achievements in each. Reads the disks.
std::vector<PlayedTitle> played_titles(uint32_t user);

// Gives a controller the first player's place, and its own to the one that was there, if any. False if the console isn't the one
// this was written for.
bool put_pad_first(uint32_t user);

// As list_entries() has it, for the hard drive, whose own listing tells the sizes too: asking for them one by one takes it
// minutes with thousands of files. Nothing for any other drive.
std::optional<std::vector<x360::FileEntry>> list_hard_drive(const std::string &folder);

enum class Firmware { Restart, PowerOff };
// Doesn't return unless it failed.
void leave_to_firmware(Firmware action);
// The Xbox's own menu. Returns only if it failed, with the reason.
std::string launch_original_menu();
// The console's clock, in seconds since 1970.
void set_system_time(int64_t seconds);

// A controller's USB numbers, the maker's in the high half. A wireless one gives 0x045E0000. Empty if there's none there.
std::optional<uint32_t> identify_pad(uint32_t user);

struct Memory {
	uint64_t total, used;
};
std::optional<Memory> read_memory();

// 16 digits that are always the same for this console, whatever its drive, and say nothing else of it. Empty if it can't be told.
std::string console_mark();
// The same for one of its drives, told apart by its size.
std::string drive_mark(const std::string &console, uint64_t bytes);

// Loads a plugin, which stays after this title ends. Empty if it loaded, else the reason.
std::string load_plugin(const char *file_name, const char *device_path);
