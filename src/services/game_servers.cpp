// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/game_servers.h"

#include <algorithm>

namespace x360 {
namespace {

constexpr size_t INDEX_BYTES_MAX = 1024 * 1024;
constexpr char INDEX[] = "games.json";

} // namespace

GameServers::GameServers(Fetch fetch, void (*on_thread)()) : fetch_(std::move(fetch)), thread_([this, on_thread] { run(on_thread); }) {}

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
			servers.push_back({ url, GameServer::Looking, had == servers_.end() ? ServerIndex{} : had->index });
		}
		servers_ = std::move(servers);
		stop_ = true;
		changes_++;
	}
	wake_.notify_one();
}

std::vector<GameServer> GameServers::list() const
{
	const std::lock_guard lock(mutex_);
	return servers_;
}

void GameServers::run(void (*on_thread)())
{
	if (on_thread)
		on_thread();
	const auto wanted = [this] { return std::find_if(servers_.begin(), servers_.end(), [](const GameServer &server) { return server.state == GameServer::Looking; }); };
	std::unique_lock lock(mutex_);
	while (true) {
		wake_.wait(lock, [&] { return ending_ || wanted() != servers_.end(); });
		if (ending_)
			return;
		const std::string url = wanted()->url;
		stop_ = false;
		lock.unlock();
		const HttpAnswer answer = fetch_({ url + INDEX, INDEX_BYTES_MAX, &stop_, nullptr });
		auto index = answer.status == 200 ? parse_server(answer.body) : std::nullopt;
		lock.lock();
		const auto server = std::find_if(servers_.begin(), servers_.end(), [&](const GameServer &one) { return one.url == url; });
		if (stop_ || server == servers_.end())
			continue;
		server->state = index ? GameServer::Ready : !answer.status ? GameServer::Unreachable : answer.status == 401 ? GameServer::Refused : GameServer::NotOne;
		if (index)
			server->index = std::move(*index);
		changes_++;
	}
}

} // namespace x360
