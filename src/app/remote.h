// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "core/mailbox.h"

namespace x360 {

// What's asked of the launcher from a computer, with FTP's SITE, for the screen's thread to do.
struct Remote {
	std::atomic<bool> restart = false; // to try a new version with no one at the console
	std::atomic<int64_t> last_upload = 0; // seconds since 1970, 0 once its games were looked for

	// An assistant's, by the MCP server, while Settings allow them.
	std::atomic<bool> assistants = false;
	std::atomic<bool> photo = false;
	Mailbox<std::string> open; // a game's path
	Mailbox<std::string> covers; // an address to add, and after a space the one it takes the place of
	Mailbox<std::string> asked, answered; // all the rest: a command, and what came of it in JSON
	std::mutex status_mutex;
	std::string status; // the console's, in JSON

	// Only in test builds.
	std::atomic<bool> shot = false;
	std::atomic<bool> stuck = false; // as if something never ended, to try turning off all the same
	std::atomic<int> check = 0; // 1 for the internal memory, 2 for the hard drive
	Mailbox<std::vector<uint16_t>> presses;
	Mailbox<std::string> play; // part of a game's path, or a plug-in's id
};
extern Remote remote;

} // namespace x360
