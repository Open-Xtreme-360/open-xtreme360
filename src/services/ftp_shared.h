// SPDX-License-Identifier: GPL-3.0-or-later
// What the FTP server and its sessions share.
#pragma once
#include <algorithm>
#include <arpa/inet.h>
#include <cstdint>
#include <netinet/in.h>
#include <string_view>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace x360 {

inline constexpr int SLICE_MS = 250; // how soon a thread that waits notices it has to stop
#ifdef MSG_NOSIGNAL
inline constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
inline constexpr int SEND_FLAGS = 0;
#endif

inline constexpr int SOCKET_BUFFER_BYTES = 255 * 1024;

inline bool printable(std::string_view text)
{
	return std::all_of(text.begin(), text.end(), [](unsigned char c) { return c >= 0x20 && c != 0x7F; });
}

// Or a connection. Closed when it goes.
class File {
public:
	explicit File(int fd = -1) : fd_(fd) {}
	~File() { reset(); }
	File(File &&other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
	File &operator=(File &&other) noexcept
	{
		reset();
		fd_ = std::exchange(other.fd_, -1);
		return *this;
	}
	bool reset()
	{
		const int fd = std::exchange(fd_, -1);
		return fd < 0 || close(fd) == 0;
	}
	int release() { return std::exchange(fd_, -1); }
	int get() const { return fd_; }
	explicit operator bool() const { return fd_ >= 0; }

private:
	int fd_;
};

inline File listen_on(uint16_t port)
{
	File file(socket(AF_INET, SOCK_STREAM, 0));
	if (!file)
		return file;
	const int on = 1;
	(void)setsockopt(file.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
	// Before the connection, as that's when TCP settles how large a window it may use.
	(void)setsockopt(file.get(), SOL_SOCKET, SO_RCVBUF, &SOCKET_BUFFER_BYTES, sizeof SOCKET_BUFFER_BYTES);
	sockaddr_in address = {};
	address.sin_family = AF_INET;
	address.sin_port = htons(port);
	if (bind(file.get(), reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0 || listen(file.get(), 8) != 0)
		return File();
	return file;
}

} // namespace x360
