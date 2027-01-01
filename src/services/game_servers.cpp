// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/game_servers.h"

#include <algorithm>
#include <utility>

namespace x360 {
namespace {

constexpr size_t INDEX_BYTES_MAX = 4 * 1024 * 1024;
constexpr char INDEX[] = "games.json";

} // namespace

GameServers::GameServers(Fetch fetch, void (*on_thread)(), Waits waits)
	: fetch_(std::move(fetch)), waits_(waits), thread_([this, on_thread] { run(on_thread); }) {}

GameServers::~GameServers()
{
	{
		const std::lock_guard lock(mutex_);
		ending_ = true;
		stop_ = true;
	}
	wake_.notify_one();
	thread_.join();
}

void GameServers::look(const std::vector<std::string> &urls)
{
	{
		const std::lock_guard lock(mutex_);
		std::vector<GameServer> servers;
		for (const std::string &url : urls) {
			// What it had still shows while it's asked again.
			const auto had = std::find_if(servers_.begin(), servers_.end(), [&](const GameServer &server) { return server.url == url; });
			servers.push_back({ url, GameServer::Looking, had == servers_.end() ? nullptr : had->index });
		}
		servers_ = std::move(servers);
		looked_ = Clock::now();
		next_.assign(servers_.size(), looked_);
		stop_ = true;
		shelf_old_ = true;
		changes_++;
	}
	wake_.notify_one();
}

void GameServers::look_again()
{
	constexpr auto MOMENTS = std::chrono::seconds(15);
	{
		const std::lock_guard lock(mutex_);
		const auto now = Clock::now();
		if (now - looked_ < MOMENTS)
			return;
		looked_ = now;
		for (Clock::time_point &next : next_)
			next = std::min(next, now);
	}
	wake_.notify_one();
}

std::vector<GameServer> GameServers::list() const
{
	const std::lock_guard lock(mutex_);
	return servers_;
}

std::shared_ptr<const Shelf> GameServers::shelf() const
{
	const std::lock_guard lock(mutex_);
	return shelf_;
}

void GameServers::run(void (*on_thread)())
{
	if (on_thread)
		on_thread();
	std::unique_lock lock(mutex_);
	while (true) {
		const auto soonest = std::min_element(next_.begin(), next_.end());
		const auto something = [this] { return ending_ || shelf_old_ || std::any_of(next_.begin(), next_.end(), [](Clock::time_point at) { return at <= Clock::now(); }); };
		if (!something()) {
			if (soonest == next_.end())
				wake_.wait(lock);
			else
				wake_.wait_until(lock, Clock::time_point(*soonest));
			continue;
		}
		if (ending_)
			return;
		if (std::exchange(shelf_old_, false)) {
			std::vector<Shelf::Place> places;
			for (const GameServer &server : servers_) {
				if (server.index)
					places.push_back({ server.index, server.url });
			}
			lock.unlock();
			auto made = make_shelf(std::move(places));
			lock.lock();
			auto old = std::exchange(last_shelf_, std::exchange(shelf_, std::move(made)));
			changes_++;
			lock.unlock();
			old.reset();
			lock.lock();
			continue;
		}
		const std::string url = servers_[static_cast<size_t>(std::find_if(next_.begin(), next_.end(), [](Clock::time_point at) { return at <= Clock::now(); }) - next_.begin())].url;
		stop_ = false;
		lock.unlock();
		const HttpAnswer answer = fetch_({ url + INDEX, INDEX_BYTES_MAX, &stop_, nullptr });
		auto index = answer.status == 200 ? parse_server(answer.body) : std::nullopt;
		lock.lock();
		const auto server = std::find_if(servers_.begin(), servers_.end(), [&](const GameServer &one) { return one.url == url; });
		if (stop_ || server == servers_.end())
			continue;
		const GameServer::State state = index ? GameServer::Ready : !answer.status ? GameServer::Unreachable : answer.status == 401 ? GameServer::Refused : GameServer::NotOne;
		next_[static_cast<size_t>(server - servers_.begin())] = Clock::now() + (index ? waits_.answered : waits_.silent);
		// The same as before changes nothing on the screen.
		const bool new_list = index && !(server->index && *server->index == *index);
		if (new_list) {
			server->index = std::make_shared<const ServerIndex>(std::move(*index));
			shelf_old_ = true;
		}
		if (new_list || server->state != state)
			changes_++;
		server->state = state;
	}
}

} // namespace x360
