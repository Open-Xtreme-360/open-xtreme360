// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "services/http.h"

namespace x360 {

struct SaveFile {
	std::string name;
	uint64_t bytes = 0;
	std::string sha256; // in lower case hexadecimal
};
// A game's saves as they were at some time, on the server.
struct SaveVersion {
	std::string when; // the server's, in UTC: "20270102-012000"
	std::string mark; // of the files it was made from, to tell whether they changed since
	std::vector<SaveFile> files;
	std::string place = {}, root = {}; // the SavePlace it's from
	uint64_t bytes() const;
};
// By title ID, and each one's newest first.
using SavedGames = std::map<uint32_t, std::vector<SaveVersion>>;
// Nothing if it isn't a list of them. What makes no sense in one is left out.
std::optional<SavedGames> parse_saves(std::string_view json);
// In seconds since 1970; 0 if it isn't a version's.
int64_t time_of_version(std::string_view when);

// A drive that may have saves. They go back to the one they came from.
struct SavePlace {
	std::string root; // such as "hdd:/"
	std::string mark; // 16 digits that tell this console and this drive apart, and say nothing else of them
	bool operator==(const SavePlace &) const = default;
};
// Whose they are. Everything on the server is under a place's mark and the profile, so a console only ever sees its own.
struct SaveOwner {
	std::string server; // its address
	std::vector<SavePlace> places;
	uint64_t profile = 0;
	bool operator==(const SaveOwner &) const = default;
};

struct SaveBackupStatus {
	enum State { Idle, Copying, Restoring, Copied, Restored, Failed };
	enum Problem { None, Network, Refused, NoSpace, Damaged, Disk };
	State state = Idle;
	Problem problem = None;
	bool restoring = false; // what failed, if it did
	uint32_t sent = 0;      // how many games had something new
	std::shared_ptr<const SavedGames> games = std::make_shared<SavedGames>();
};

// Keeps copies of a profile's saves on the user's server, and brings them back, on a thread of its own.
class SaveBackup {
public:
	struct Settings {
		Fetch fetch;
		Pull pull;
		Push push;
		void (*on_thread)() = nullptr;
	};
	explicit SaveBackup(Settings settings);
	~SaveBackup(); // stops. What was half sent doesn't count, and what was half brought never replaced anything
	SaveBackup(const SaveBackup &) = delete;
	SaveBackup &operator=(const SaveBackup &) = delete;

	// Sends the games that have changed since their last version.
	void back_up(const SaveOwner &owner);
	// Puts a version in the place of what the console has, which goes to a folder of its own until the next time.
	void restore(const SaveOwner &owner, uint32_t title, const std::string &when, const std::string &place);
	bool busy() const; // from the moment it's asked

	SaveBackupStatus status() const;
	uint32_t changes() const { return changes_.load(std::memory_order_acquire); } // goes up as the status does

private:
	struct Wanted {
		SaveOwner owner;
		uint32_t title = 0;
		std::string when = {}, place = {}; // empty to copy
	};
	using Problem = SaveBackupStatus::Problem;
	void run();
	Problem list(const SaveOwner &owner);
	Problem send_all(const SaveOwner &owner);
	Problem send_place(const SaveOwner &owner, const SavePlace &place, uint32_t &sent);
	Problem send(const SaveOwner &owner, const SavePlace &place, const std::string &title, const std::vector<SaveFile> &files, const std::string &mark);
	Problem bring(const Wanted &wanted);
	void change(const std::function<void(SaveBackupStatus &)> &how);

	const Settings settings_;
	mutable std::mutex mutex_;
	std::condition_variable wake_;
	SaveBackupStatus status_;
	std::vector<Wanted> wanted_;
	bool working_ = false;
	std::atomic<uint32_t> changes_ = 0;
	std::atomic<bool> stop_ = false;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
