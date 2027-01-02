// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/plugin.h"
#include "services/http.h"
#include "services/updater.h"

namespace x360 {

struct PluginStatus {
	enum State { Idle, Looking, Installing, Removing };
	State state = Looking; // from the moment it's asked for; at first, for what's on the disk
	std::string id = {}; // of the one that's being installed or removed
	int percent = 0;
	UpdateStatus::Error error = UpdateStatus::None; // how the last thing asked ended
	bool looked = false; // the catalog came from the network since this started
	bool operator==(const PluginStatus &) const = default;
};

struct PluginSettings {
	std::string folder;      // each plug-in is a folder of this one
	std::string running;     // the launcher's version
	std::string catalog_url; // its signature is beside it, ending in .sig
	std::string public_key;
	Fetch fetch;
	void (*on_thread)() = nullptr;
	std::string games_folder = {}; // where the free games go, such as "hdd:/Roms"
};

// Installs and removes plug-ins, on a thread of its own. Only what the signed catalog lists is ever downloaded, and a
// plug-in takes its place whole or not at all, so turning the console off in the middle leaves the one there was.
class PluginStore {
public:
	explicit PluginStore(PluginSettings settings);
	~PluginStore(); // gives up what's running
	PluginStore(const PluginStore &) = delete;
	PluginStore &operator=(const PluginStore &) = delete;

	// Done in order.
	void look();
	void install(const std::string &id); // or update; with FREE_GAME before it, a game
	void check_games(); // whether each is still on the drive
	void remove(const std::string &id);

	PluginStatus status() const;
	// Goes up whenever either list below changes, which costs nothing to ask.
	uint32_t changes() const { return changes_.load(std::memory_order_acquire); }
	std::vector<Plugin> installed() const;
	std::vector<Plugin> available() const; // those for this launcher, whether or not they're installed

	std::vector<FreeGame> games() const;

private:
	struct Job {
		PluginStatus::State kind;
		std::string id;
	};
	void run();
	void post(Job job);
	void show_next();
	void read_installed();
	void read_kept_catalog();
	bool take_catalog(const std::string &text, const std::string &signature);
	UpdateStatus::Error bring_catalog();
	UpdateStatus::Error bring(const std::string &id);
	UpdateStatus::Error bring_game(const std::string &id);
	void read_games();
	std::string game_path(const FreeGame &game) const { return settings_.games_folder + "/" + game.path(); }
	UpdateStatus::Error drop(const std::string &id);
	std::string path(const std::string &name) const { return settings_.folder + "/" + name; }

	const PluginSettings settings_;
	mutable std::mutex mutex_;
	std::condition_variable wake_;
	std::vector<Job> jobs_;
	PluginStatus status_;
	std::vector<Plugin> installed_, available_;
	std::vector<FreeGame> games_;
	uint32_t number_ = 0; // the catalog's
	uint64_t bytes_ = 0, before_ = 0; // of what's being installed, and of its files that came
	std::atomic<uint64_t> received_ = 0;
	std::atomic<uint32_t> changes_ = 0;
	std::atomic<bool> stop_ = false;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
