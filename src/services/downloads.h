// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/game_server.h"
#include "services/http.h"

namespace x360 {

struct Download {
	enum State { Waiting, Running, Retrying, Paused, Failed, Done };
	enum Error { None, Network, NoSpace, Exists, Damaged, Storage, Server };
	std::string server; // its address
	ServerGame game;
	State state = Waiting;
	Error error = None; // why it failed, or is trying again
	uint64_t done = 0, total = 0;
	uint32_t speed = 0;  // bytes a second
	int retry_in = 0;    // seconds
	bool operator==(const Download &) const = default;
};
// Coming, or to come with nobody doing anything.
inline bool is_active(const Download &one) { return one.state == Download::Waiting || one.state == Download::Running || one.state == Download::Retrying; }

struct DownloadSettings {
	std::string drive;  // where the games go, such as "hdd:/"
	std::string folder; // for the queue and for what isn't whole yet, on the same drive
	Pull pull;
	Fetch fetch;
	uint64_t (*free_bytes)(const std::string &drive) = nullptr;
	void (*on_thread)() = nullptr;
	int first_wait_ms = 1000; // before trying again; it doubles each time, up to a minute
};

// Brings games from the user's server, one at a time, on a thread of its own. Each block is checked before it's written,
// so a connection that drops, a wrong block or the console being turned off loses at most the block it was on. A game
// gets to its place only when all of it is here.
class Downloads {
public:
	explicit Downloads(DownloadSettings settings);
	~Downloads(); // stops, and goes on the next time
	Downloads(const Downloads &) = delete;
	Downloads &operator=(const Downloads &) = delete;

	void add(const std::string &server, const ServerGame &game);
	void pause(const std::string &id);
	void resume(const std::string &id); // after a pause or a failure
	void remove(const std::string &id); // and what came of it, if it isn't done
	// While something else needs the network and the disk. What was coming waits, and goes on from where it was.
	void hold(bool held);

	std::vector<Download> list() const;
	// Goes up with each game that gets to its place.
	uint32_t arrived() const { return arrived_.load(std::memory_order_acquire); }

private:
	struct Item {
		Download shown;
		bool removed = false;
	};
	void run();
	Item *find(const std::string &id);
	void change(const std::string &id, const std::function<void(Item &)> &how);
	void load();
	void save();
	Download::Error bring(const Download &download);
	Download::Error bring_file(const Download &download, const ServerFile &file, const std::string &part);
	Download::Error place(const std::vector<ServerFile> &files, const std::string &folder);
	void count(uint64_t bytes);
	std::string folder_of(const Download &download) const;

	const DownloadSettings settings_;
	mutable std::mutex mutex_;
	std::condition_variable wake_;
	std::vector<Item> items_;
	std::string current_;
	bool ending_ = false, unsaved_ = false, held_ = false;
	std::atomic<bool> stop_ = false; // what's running
	std::atomic<uint32_t> arrived_ = 0;
	uint64_t progress_ = 0;          // bytes that came since the last time it had to try again
	int64_t speed_since_ = 0;
	uint64_t speed_bytes_ = 0;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
