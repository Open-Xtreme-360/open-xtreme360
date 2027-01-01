// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/game_server.h"
#include "services/http.h"

namespace x360 {

struct GameServer {
	enum State { Looking, Ready, Unreachable, Refused, NotOne }; // Refused is a wrong password
	std::string url;
	State state = Looking;
	ServerIndex index = {};
};

// Brings the lists of the user's servers, on a thread of its own.
class GameServers {
public:
	explicit GameServers(Fetch fetch, void (*on_thread)() = nullptr);
	~GameServers();
	GameServers(const GameServers &) = delete;
	GameServers &operator=(const GameServers &) = delete;

	// In place of those there were. All are asked again.
	void look(const std::vector<std::string> &urls);

	std::vector<GameServer> list() const;
	// Goes up whenever the list changes, which costs nothing to ask.
	uint32_t changes() const { return changes_.load(std::memory_order_acquire); }

private:
	void run(void (*on_thread)());

	const Fetch fetch_;
	mutable std::mutex mutex_;
	std::condition_variable wake_;
	std::vector<GameServer> servers_;
	bool ending_ = false;
	std::atomic<bool> stop_ = false;
	std::atomic<uint32_t> changes_ = 0;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
