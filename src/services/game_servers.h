// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/shelf.h"
#include "services/http.h"

namespace x360 {

struct GameServer {
	enum State { Looking, Ready, Unreachable, Refused, NotOne }; // Refused is a wrong password
	std::string url;
	State state = Looking;
	std::shared_ptr<const ServerIndex> index = nullptr; // nothing until it answers
};

// Brings the lists of the user's servers, on a thread of its own, and asks again from time to time: new games show by themselves,
// and a computer that was off is found once it's on.
class GameServers {
public:
	struct Waits {
		std::chrono::milliseconds answered = std::chrono::minutes(5), silent = std::chrono::seconds(30);
	};
	explicit GameServers(Fetch fetch, void (*on_thread)() = nullptr) : GameServers(std::move(fetch), on_thread, Waits()) {}
	GameServers(Fetch fetch, void (*on_thread)(), Waits waits);
	~GameServers();
	GameServers(const GameServers &) = delete;
	GameServers &operator=(const GameServers &) = delete;

	// In place of those there were. All are asked again.
	void look(const std::vector<std::string> &urls);
	// Asks the same ones again, as someone is looking at their games. Does nothing if that was moments ago.
	void look_again();

	std::vector<GameServer> list() const;
	// What they all have, never null.
	std::shared_ptr<const Shelf> shelf() const;
	// Goes up whenever the list changes, which costs nothing to ask.
	uint32_t changes() const { return changes_.load(std::memory_order_acquire); }

private:
	void run(void (*on_thread)());

	using Clock = std::chrono::steady_clock;
	const Fetch fetch_;
	const Waits waits_;
	mutable std::mutex mutex_;
	std::condition_variable wake_;
	std::vector<GameServer> servers_;
	Clock::time_point looked_ = {};
	std::vector<Clock::time_point> next_; // when each is asked again
	std::shared_ptr<const Shelf> shelf_ = std::make_shared<Shelf>();
	std::shared_ptr<const Shelf> last_shelf_; // for the screen not to be who frees it
	bool shelf_old_ = false;
	bool ending_ = false;
	std::atomic<bool> stop_ = false;
	std::atomic<uint32_t> changes_ = 0;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
