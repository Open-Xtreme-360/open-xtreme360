// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/internet_clock.h"

#include <array>
#include <chrono>
#include <netdb.h>
#include <netinet/in.h>
#include <optional>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "core/clock.h"

namespace x360 {
namespace {

// Public ones, which ask for no account. The second is for when the first doesn't answer.
constexpr const char *SERVERS[] = { "time.cloudflare.com", "pool.ntp.org" };
constexpr int TRIES = 2, TICKS = 15, TICK_MS = 100;

std::optional<int64_t> ask(const char *server, const std::atomic<bool> &stop)
{
	addrinfo hints = {}, *found = nullptr;
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_DGRAM;
	if (getaddrinfo(server, "123", &hints, &found) != 0 || !found)
		return std::nullopt;
	std::optional<int64_t> time;
	const int fd = socket(AF_INET, SOCK_DGRAM, 0);
	for (int attempt = 0; fd >= 0 && attempt < TRIES && !time && !stop; attempt++) {
		const auto mark = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
		const TimePacket question = time_question(mark);
		if (sendto(fd, question.data(), question.size(), 0, found->ai_addr, found->ai_addrlen) != static_cast<ssize_t>(question.size()))
			break;
		for (int tick = 0; tick < TICKS && !time && !stop; tick++) {
			pollfd one = { fd, POLLIN, 0 };
			if (poll(&one, 1, TICK_MS) <= 0)
				continue;
			TimePacket answer = {};
			const ssize_t size = recv(fd, answer.data(), answer.size(), 0);
			if (size > 0)
				time = read_time(Bytes(answer).first(static_cast<size_t>(size)), mark);
		}
	}
	if (fd >= 0)
		close(fd);
	freeaddrinfo(found);
	return time;
}

} // namespace

InternetClock::InternetClock(std::function<void(int64_t)> set_time, std::function<void()> on_thread)
	: thread_([this, set_time = std::move(set_time), on_thread = std::move(on_thread)] {
		  if (on_thread)
			  on_thread();
		  run(set_time);
		  done_.store(true, std::memory_order_release);
	  })
{
}

InternetClock::~InternetClock()
{
	stop_ = true;
	thread_.join();
}

void InternetClock::run(const std::function<void(int64_t)> &set_time)
{
	for (const char *const server : SERVERS) {
		if (stop_)
			return;
		if (const auto time = ask(server, stop_))
			return set_time(*time);
	}
}

} // namespace x360
