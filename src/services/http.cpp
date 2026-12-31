// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/http.h"

#include <algorithm>
#include <charconv>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace x360 {
namespace {

constexpr int QUIET_MS = 8000; // without a byte
constexpr int TICK_MS = 100;
constexpr size_t HEADERS_MAX = 16 * 1024;

struct Socket {
	int fd = -1;
	~Socket()
	{
		if (fd >= 0)
			close(fd);
	}
};

bool wait_for(int fd, short events, const std::atomic<bool> *stop)
{
	for (int waited = 0; waited < QUIET_MS; waited += TICK_MS) {
		if (stop && *stop)
			return false;
		pollfd one = { fd, events, 0 };
		const int ready = poll(&one, 1, TICK_MS);
		if (ready != 0)
			return ready > 0;
	}
	return false;
}

bool open_socket(Socket &to, const std::string &host, uint16_t port, const std::atomic<bool> *stop)
{
	addrinfo hints = {}, *found = nullptr;
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &found) != 0 || !found)
		return false;
	to.fd = socket(AF_INET, SOCK_STREAM, 0);
	bool open = to.fd >= 0 && fcntl(to.fd, F_SETFL, O_NONBLOCK) == 0;
	if (open && connect(to.fd, found->ai_addr, found->ai_addrlen) != 0) {
		int error = 0;
		socklen_t size = sizeof error;
		open = errno == EINPROGRESS && wait_for(to.fd, POLLOUT, stop) && getsockopt(to.fd, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && error == 0;
	}
	freeaddrinfo(found);
	return open;
}

} // namespace

HttpAnswer http_get(const std::string &host, uint16_t port, const std::string &path, size_t bytes_max, const std::atomic<bool> *stop)
{
	Socket connection;
	if (!open_socket(connection, host, port, stop))
		return {};
	// 1.0, so that the answer comes whole and the connection's end is the file's.
	const std::string ask = "GET " + path + " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: Mozilla/5.0\r\nConnection: close\r\n\r\n";
	for (size_t sent = 0; sent < ask.size();) {
		if (!wait_for(connection.fd, POLLOUT, stop))
			return {};
		const ssize_t count = send(connection.fd, ask.data() + sent, ask.size() - sent, 0);
		if (count <= 0)
			return {};
		sent += static_cast<size_t>(count);
	}
	std::string all;
	size_t body = std::string::npos;
	char piece[8192];
	while (true) {
		if (!wait_for(connection.fd, POLLIN, stop))
			return {};
		const ssize_t count = recv(connection.fd, piece, sizeof piece, 0);
		if (count < 0)
			return {};
		if (count == 0)
			break;
		all.append(piece, static_cast<size_t>(count));
		if (body == std::string::npos) {
			const size_t end = all.find("\r\n\r\n");
			if (end != std::string::npos)
				body = end + 4;
			else if (all.size() > HEADERS_MAX)
				return {};
		}
		if (body != std::string::npos && all.size() - body > bytes_max)
			return {};
	}
	if (body == std::string::npos || !all.starts_with("HTTP/1.") || all.size() < 12)
		return {};
	HttpAnswer answer;
	std::from_chars(all.data() + 9, all.data() + 12, answer.status);
	std::string headers = all.substr(0, body);
	std::transform(headers.begin(), headers.end(), headers.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
	answer.body = all.substr(body);
	// Cut short, it's as good as none.
	constexpr std::string_view LENGTH = "\r\ncontent-length:";
	if (const size_t at = headers.find(LENGTH); at != std::string::npos) {
		const char *from = headers.data() + at + LENGTH.size();
		while (*from == ' ')
			from++;
		size_t length = 0;
		std::from_chars(from, headers.data() + headers.size(), length);
		if (length != answer.body.size())
			return {};
	}
	return answer;
}

} // namespace x360
