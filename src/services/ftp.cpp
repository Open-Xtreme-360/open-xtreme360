// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/ftp.h"

#include <algorithm>
#include <cJSON.h>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace x360 {
namespace {

constexpr uint32_t CLIENTS_MAX = 6;
constexpr uint32_t PASSWORD_TRIES = 3;
constexpr size_t LINE_BYTES_MAX = 1024;
// Whole clusters at a time keep the hard disk fast, and the network's own buffer fills while they're written.
constexpr size_t TRANSFER_BYTES = 256 * 1024;
constexpr int SOCKET_BUFFER_BYTES = 255 * 1024;
constexpr size_t LISTING_BYTES = 32 * 1024;
constexpr int SLICE_MS = 250; // how soon a thread that waits notices it has to stop
constexpr int IDLE_MS = 10 * 60 * 1000;
constexpr int CONNECT_MS = 15 * 1000;
constexpr int STALLED_MS = 60 * 1000;

#ifdef MSG_NOSIGNAL
constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
constexpr int SEND_FLAGS = 0;
#endif

using Clock = std::chrono::steady_clock;

uint32_t milliseconds(Clock::duration time)
{
	return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(time).count());
}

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
	int get() const { return fd_; }
	explicit operator bool() const { return fd_ >= 0; }

private:
	int fd_;
};

bool printable(std::string_view text)
{
	return std::all_of(text.begin(), text.end(), [](unsigned char c) { return c >= 0x20 && c != 0x7F; });
}

char lower(char c)
{
	return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}

bool same_name(std::string_view a, std::string_view b)
{
	return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) { return lower(x) == lower(y); });
}

// Takes as long whichever character is wrong.
bool same_secret(std::string_view a, std::string_view b)
{
	unsigned difference = a.size() != b.size();
	for (size_t i = 0; i < a.size(); i++)
		difference |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b.empty() ? 0 : b[i % b.size()]);
	return difference == 0;
}

// Where path leads from folder, always from the top and never above it. Nothing if it holds what no name here may.
std::optional<std::string> resolve(std::string_view folder, std::string_view path)
{
	if (!printable(path) || path.find_first_of("\\:") != path.npos)
		return std::nullopt;
	std::vector<std::string_view> parts;
	const auto add = [&](std::string_view from) {
		while (!from.empty()) {
			const std::string_view part = from.substr(0, from.find('/'));
			from.remove_prefix(std::min(from.size(), part.size() + 1));
			if (part == "..") {
				if (!parts.empty())
					parts.pop_back();
			} else if (!part.empty() && part != ".") {
				parts.push_back(part);
			}
		}
	};
	if (!path.starts_with('/'))
		add(folder);
	add(path);
	std::string result;
	for (const std::string_view part : parts)
		(result += '/') += part;
	return result.empty() ? "/" : result;
}

File listen_on(uint16_t port)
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

std::string listing_time(time_t seconds, const char *format)
{
	tm when = {};
	char text[32];
	if (!gmtime_r(&seconds, &when) || strftime(text, sizeof text, format, &when) == 0)
		return {};
	return text;
}

struct CloseDirectory {
	void operator()(DIR *directory) const { closedir(directory); }
};

} // namespace

std::optional<FtpAccount> parse_ftp_account(std::string_view text)
{
	const std::unique_ptr<cJSON, void (*)(cJSON *)> json(cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete);
	const char *const user = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json.get(), "user"));
	const char *const password = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json.get(), "password"));
	if (!user || !password)
		return std::nullopt;
	FtpAccount account{ user, password };
	if (account.user.empty() || account.user.size() > 32 || account.password.size() < 6 || account.password.size() > 64
		|| !printable(account.user) || !printable(account.password))
		return std::nullopt;
	return account;
}

std::string write_ftp_account(const FtpAccount &account)
{
	const std::unique_ptr<cJSON, void (*)(cJSON *)> json(cJSON_CreateObject(), cJSON_Delete);
	cJSON_AddStringToObject(json.get(), "user", account.user.c_str());
	cJSON_AddStringToObject(json.get(), "password", account.password.c_str());
	const std::unique_ptr<char, void (*)(void *)> text(cJSON_Print(json.get()), cJSON_free);
	return text ? std::string(text.get()) + "\n" : std::string();
}

class FtpServer::Session {
public:
	Session(FtpServer &server, File control) : server_(server), control_(std::move(control)) {}

	void run()
	{
		socklen_t length = sizeof peer_;
		if (getpeername(control_.get(), reinterpret_cast<sockaddr *>(&peer_), &length) != 0 || !unblock(control_.get()))
			return;
		reply(220, "Xtreme360");
		std::string line;
		while (!leaving_ && read_line(line))
			run_command(line);
	}

private:
	static bool unblock(int fd)
	{
		const int flags = fcntl(fd, F_GETFL, 0);
		return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
	}

	bool wait(int fd, short events, int timeout_ms) const
	{
		for (int waited = 0; waited < timeout_ms; waited += SLICE_MS) {
			if (server_.stop_.load(std::memory_order_relaxed))
				return false;
			pollfd item = { fd, events, 0 };
			const int ready = poll(&item, 1, SLICE_MS);
			if (ready != 0)
				return ready > 0;
		}
		return false;
	}

	static bool would_block() { return errno == EAGAIN || errno == EWOULDBLOCK; }

	// 0 is the end, below 0 an error or too long a wait.
	ssize_t receive(int fd, char *buffer, size_t bytes, int timeout_ms) const
	{
		for (;;) {
			const ssize_t count = recv(fd, buffer, bytes, 0);
			if (count >= 0 || !would_block())
				return count;
			if (!wait(fd, POLLIN, timeout_ms))
				return -1;
		}
	}

	bool send_all(int fd, std::string_view data) const
	{
		while (!data.empty()) {
			if (server_.stop_.load(std::memory_order_relaxed))
				return false;
			const ssize_t count = send(fd, data.data(), data.size(), SEND_FLAGS);
			if (count > 0)
				data.remove_prefix(static_cast<size_t>(count));
			else if (!would_block() || !wait(fd, POLLOUT, STALLED_MS))
				return false;
		}
		return true;
	}

	void reply(int code, std::string_view text)
	{
		if (!send_all(control_.get(), std::to_string(code) + " " + std::string(text) + "\r\n"))
			leaving_ = true;
	}

	bool read_line(std::string &line)
	{
		for (;;) {
			const size_t end = input_.find('\n');
			if (end != input_.npos) {
				line = input_.substr(0, end);
				input_.erase(0, end + 1);
				if (line.ends_with('\r'))
					line.pop_back();
				return true;
			}
			if (input_.size() > LINE_BYTES_MAX)
				return false;
			char buffer[512];
			const ssize_t count = receive(control_.get(), buffer, sizeof buffer, IDLE_MS);
			if (count <= 0)
				return false;
			input_.append(buffer, static_cast<size_t>(count));
		}
	}

	// The real path of one that starts at the top; empty for the top itself or a drive there isn't.
	std::string real(std::string_view path, bool *is_drive = nullptr) const
	{
		path.remove_prefix(1);
		const std::string_view name = path.substr(0, path.find('/'));
		const std::string_view rest = path.substr(std::min(path.size(), name.size() + 1));
		if (is_drive)
			*is_drive = rest.empty();
		for (const FtpDrive &drive : server_.settings_.drives) {
			if (same_name(drive.name, name))
				return drive.root + std::string(rest);
		}
		return {};
	}

	// The real path of a file or folder that may be changed, which a drive itself may not. Replies if there's none.
	std::string changeable(std::string_view argument)
	{
		const auto path = resolve(folder_, argument);
		bool is_drive = true;
		std::string found = path && !argument.empty() ? real(*path, &is_drive) : std::string();
		if (!found.empty() && !is_drive)
			return found;
		reply(550, "Not allowed here");
		return {};
	}

	void done(bool worked, int code, std::string_view text)
	{
		if (worked)
			reply(code, text);
		else
			reply(550, strerror(errno));
	}

	void open_passive(bool extended)
	{
		listener_ = listen_on(0);
		sockaddr_in own = {}, at = {};
		socklen_t length = sizeof own;
		if (!listener_ || getsockname(control_.get(), reinterpret_cast<sockaddr *>(&own), &length) != 0
			|| (length = sizeof at, getsockname(listener_.get(), reinterpret_cast<sockaddr *>(&at), &length) != 0)) {
			listener_.reset();
			reply(425, "No port to listen on");
			return;
		}
		const unsigned port = ntohs(at.sin_port);
		char text[80];
		if (extended) {
			snprintf(text, sizeof text, "Entering extended passive mode (|||%u|)", port);
		} else {
			const auto ip = static_cast<unsigned>(ntohl(own.sin_addr.s_addr));
			snprintf(text, sizeof text, "Entering passive mode (%u,%u,%u,%u,%u,%u)", ip >> 24, ip >> 16 & 255, ip >> 8 & 255,
				ip & 255, port >> 8, port & 255);
		}
		reply(extended ? 229 : 227, text);
	}

	// The transfer's connection, which has to come from the client's own address.
	File open_data()
	{
		const File listener = std::move(listener_);
		if (!listener) {
			reply(425, "Use PASV or EPSV first");
			return File();
		}
		reply(150, "Opening the transfer");
		while (wait(listener.get(), POLLIN, CONNECT_MS)) {
			sockaddr_in from = {};
			socklen_t length = sizeof from;
			File data(accept(listener.get(), reinterpret_cast<sockaddr *>(&from), &length));
			if (!data)
				break;
			if (from.sin_addr.s_addr != peer_.sin_addr.s_addr || !unblock(data.get()))
				continue;
			(void)setsockopt(data.get(), SOL_SOCKET, SO_RCVBUF, &SOCKET_BUFFER_BYTES, sizeof SOCKET_BUFFER_BYTES);
			(void)setsockopt(data.get(), SOL_SOCKET, SO_SNDBUF, &SOCKET_BUFFER_BYTES, sizeof SOCKET_BUFFER_BYTES);
			return data;
		}
		reply(425, "The transfer never connected");
		return File();
	}

	char *buffer()
	{
		if (buffer_.empty())
			buffer_.resize(TRANSFER_BYTES);
		return buffer_.data();
	}

	void send_file(std::string_view argument)
	{
		const off_t offset = std::exchange(offset_, 0);
		const auto path = resolve(folder_, argument);
		const std::string found = path ? real(*path) : std::string();
		struct stat info;
		if (found.empty() || stat(found.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
			reply(550, "No such file");
			return;
		}
		const File file(open(found.c_str(), O_RDONLY));
		if (!file || lseek(file.get(), offset, SEEK_SET) != offset) {
			reply(550, strerror(errno));
			return;
		}
		File data = open_data();
		if (!data)
			return;
		const Clock::time_point start = Clock::now();
		Clock::duration disk = {};
		uint64_t bytes = 0;
		ssize_t count;
		for (;;) {
			const Clock::time_point reading = Clock::now();
			count = read(file.get(), buffer(), TRANSFER_BYTES);
			disk += Clock::now() - reading;
			if (count <= 0)
				break;
			if (!send_all(data.get(), std::string_view(buffer(), static_cast<size_t>(count)))) {
				tell(false, false, bytes, start, disk);
				reply(426, "The transfer was cut");
				return;
			}
			bytes += static_cast<uint64_t>(count);
			server_.sent_.fetch_add(static_cast<uint64_t>(count), std::memory_order_relaxed);
		}
		end_data(data);
		tell(false, count == 0, bytes, start, disk);
		reply(count == 0 ? 226 : 451, count == 0 ? "Done" : "Reading failed");
	}

	void receive_file(std::string_view argument, bool append)
	{
		const off_t offset = std::exchange(offset_, 0);
		const std::string path = changeable(argument);
		if (path.empty())
			return;
		File file(open(path.c_str(), O_WRONLY | O_CREAT | (append || offset ? 0 : O_TRUNC), 0644));
		if (!file || lseek(file.get(), append ? 0 : offset, append ? SEEK_END : SEEK_SET) < 0) {
			reply(550, strerror(errno));
			return;
		}
		const File data = open_data();
		if (!data)
			return;
		const Clock::time_point start = Clock::now();
		Clock::duration disk = {};
		uint64_t bytes = 0;
		size_t filled = 0;
		ssize_t count;
		bool written = true;
		do {
			count = receive(data.get(), buffer() + filled, TRANSFER_BYTES - filled, STALLED_MS);
			if (count > 0)
				filled += static_cast<size_t>(count);
			// What came before a cut is kept, so that the client can go on from there.
			if (filled == TRANSFER_BYTES || (count <= 0 && filled > 0)) {
				const Clock::time_point writing = Clock::now();
				written = write_all(file.get(), filled);
				disk += Clock::now() - writing;
				bytes += filled;
				server_.received_.fetch_add(filled, std::memory_order_relaxed);
				filled = 0;
			}
		} while (count > 0 && written);
		const int error = errno;
		const bool closed = file.reset();
		tell(true, count == 0 && written && closed, bytes, start, disk);
		if (!closed || !written)
			reply(452, written ? "Closing the file failed" : strerror(error));
		else
			reply(count == 0 ? 226 : 426, count == 0 ? "Done" : "The transfer was cut");
	}

	void tell(bool upload, bool complete, uint64_t bytes, Clock::time_point start, Clock::duration disk) const
	{
		if (server_.settings_.on_transfer)
			server_.settings_.on_transfer({ upload, complete, bytes, milliseconds(Clock::now() - start), milliseconds(disk) });
	}

	bool write_all(int fd, size_t bytes)
	{
		for (size_t at = 0; at < bytes;) {
			const ssize_t count = write(fd, buffer() + at, bytes - at);
			if (count <= 0)
				return false;
			at += static_cast<size_t>(count);
		}
		return true;
	}

	static void end_data(File &data)
	{
		// The end goes out after all that's still queued, where closing at once could drop it.
		(void)shutdown(data.get(), SHUT_WR);
	}

	enum class Listing { Long, Names, Facts };

	static std::string describe(const std::string &name, const struct stat &info, Listing listing)
	{
		const bool folder = S_ISDIR(info.st_mode);
		const auto bytes = static_cast<unsigned long long>(folder ? 0 : info.st_size);
		char text[96];
		switch (listing) {
		case Listing::Names: return name + "\r\n";
		case Listing::Facts:
			snprintf(text, sizeof text, "type=%s;size=%llu;modify=", folder ? "dir" : "file", bytes);
			return text + listing_time(info.st_mtime, "%Y%m%d%H%M%S") + "; " + name + "\r\n";
		case Listing::Long: break;
		}
		// The time of day if it's within the last half year, else the year, as ls has it.
		const bool recent = info.st_mtime > time(nullptr) - 182 * 24 * 60 * 60;
		snprintf(text, sizeof text, "%crw%crw%crw%c   1 xtreme xtreme %12llu ", folder ? 'd' : '-', folder ? 'x' : '-',
			folder ? 'x' : '-', folder ? 'x' : '-', bytes);
		return text + listing_time(info.st_mtime, recent ? "%b %d %H:%M" : "%b %d  %Y") + " " + name + "\r\n";
	}

	void list(std::string_view argument, Listing listing)
	{
		// Clients pass ls's options, as in LIST -la.
		while (listing != Listing::Facts && argument.starts_with('-')) {
			argument.remove_prefix(std::min(argument.size(), argument.find(' ')));
			argument.remove_prefix(std::min(argument.size(), argument.find_first_not_of(' ')));
		}
		const auto path = resolve(folder_, argument);
		const std::string found = path ? real(*path) : std::string();
		std::unique_ptr<DIR, CloseDirectory> directory(found.empty() ? nullptr : opendir(found.c_str()));
		struct stat single = {};
		const bool is_file = !directory && !found.empty() && listing != Listing::Facts && stat(found.c_str(), &single) == 0
			&& S_ISREG(single.st_mode);
		if (!path || (*path != "/" && !directory && !is_file)) {
			reply(550, "No such folder");
			return;
		}
		File data = open_data();
		if (!data)
			return;
		std::string text;
		if (is_file) {
			text = describe(path->substr(path->rfind('/') + 1), single, listing);
		} else if (!directory) {
			for (const FtpDrive &drive : server_.settings_.drives) {
				// One that's unplugged is left out.
				const std::unique_ptr<DIR, CloseDirectory> plugged(opendir(drive.root.c_str()));
				struct stat info = {};
				info.st_mode = S_IFDIR;
				info.st_mtime = time(nullptr);
				if (plugged)
					text += describe(drive.name, info, listing);
			}
		} else {
			const std::string base = found.ends_with('/') ? found : found + "/";
			while (const dirent *const entry = readdir(directory.get())) {
				const std::string name = entry->d_name;
				struct stat info;
				if (name == "." || name == ".." || stat((base + name).c_str(), &info) != 0)
					continue;
				text += describe(name, info, listing);
				if (text.size() >= LISTING_BYTES) {
					if (!send_all(data.get(), text)) {
						reply(426, "The transfer was cut");
						return;
					}
					text.clear();
				}
			}
		}
		if (!send_all(data.get(), text)) {
			reply(426, "The transfer was cut");
			return;
		}
		end_data(data);
		reply(226, "Done");
	}

	void change_folder(std::string_view argument)
	{
		const auto path = resolve(folder_, argument);
		const std::string found = path ? real(*path) : std::string();
		const std::unique_ptr<DIR, CloseDirectory> directory(found.empty() ? nullptr : opendir(found.c_str()));
		if (!path || (*path != "/" && !directory)) {
			reply(550, "No such folder");
			return;
		}
		folder_ = *path;
		reply(250, "Done");
	}

	void show_file(std::string_view argument, bool size)
	{
		const auto path = resolve(folder_, argument);
		const std::string found = path ? real(*path) : std::string();
		struct stat info;
		if (found.empty() || stat(found.c_str(), &info) != 0 || !S_ISREG(info.st_mode))
			reply(550, "No such file");
		else
			reply(213, size ? std::to_string(static_cast<unsigned long long>(info.st_size))
				: listing_time(info.st_mtime, "%Y%m%d%H%M%S"));
	}

	void log_in(std::string_view password)
	{
		const FtpAccount &account = server_.settings_.account;
		const bool user = same_secret(user_, account.user);
		if (same_secret(password, account.password) && user) {
			logged_in_ = true;
			reply(230, "Welcome");
			return;
		}
		// Slow, so that passwords can't be guessed by trying them all.
		for (int waited = 0; waited < 1000 && !server_.stop_; waited += SLICE_MS)
			std::this_thread::sleep_for(std::chrono::milliseconds(SLICE_MS));
		if (++wrong_ >= PASSWORD_TRIES) {
			reply(421, "Too many tries");
			leaving_ = true;
		} else {
			reply(530, "Wrong user or password");
		}
	}

	void run_command(std::string_view line)
	{
		std::string command(line.substr(0, line.find(' ')));
		for (char &c : command)
			c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
		const std::string_view argument = line.substr(std::min(line.size(), command.size() + 1));

		if (command == "USER") {
			user_ = argument;
			logged_in_ = false;
			reply(331, "Password, please");
		} else if (command == "PASS") {
			log_in(argument);
		} else if (command == "QUIT") {
			reply(221, "Bye");
			leaving_ = true;
		} else if (command == "FEAT") {
			if (!send_all(control_.get(), "211-Features\r\n EPSV\r\n MDTM\r\n MLST type*;size*;modify*;\r\n PASV\r\n"
				" REST STREAM\r\n SIZE\r\n UTF8\r\n211 End\r\n"))
				leaving_ = true;
		} else if (command == "SYST") {
			reply(215, "UNIX Type: L8");
		} else if (command == "NOOP") {
			reply(200, "OK");
		} else if (!logged_in_) {
			reply(530, "Log in first");
		} else {
			run_file_command(command, argument);
		}
	}

	void run_file_command(std::string_view command, std::string_view argument)
	{
		const std::string rename_from = command == "RNTO" ? std::exchange(rename_from_, {}) : std::string();
		if (command == "PWD" || command == "XPWD") {
			reply(257, "\"" + folder_ + "\"");
		} else if (command == "CWD" || command == "XCWD") {
			change_folder(argument);
		} else if (command == "CDUP" || command == "XCUP") {
			change_folder("..");
		} else if (command == "TYPE" || command == "OPTS" || command == "MODE" || command == "STRU") {
			reply(200, "OK"); // files always go as they are
		} else if (command == "PASV" || command == "EPSV") {
			open_passive(command == "EPSV");
		} else if (command == "LIST") {
			list(argument, Listing::Long);
		} else if (command == "NLST") {
			list(argument, Listing::Names);
		} else if (command == "MLSD") {
			list(argument, Listing::Facts);
		} else if (command == "RETR") {
			send_file(argument);
		} else if (command == "STOR" || command == "APPE") {
			receive_file(argument, command == "APPE");
		} else if (command == "REST") {
			long long offset = -1;
			const auto end = argument.data() + argument.size();
			const auto [last, error] = std::from_chars(argument.data(), end, offset);
			const bool valid = error == std::errc() && last == end && offset >= 0;
			offset_ = valid ? static_cast<off_t>(offset) : 0;
			reply(valid ? 350 : 501, valid ? "Send RETR or STOR" : "Not a position");
		} else if (command == "SIZE" || command == "MDTM") {
			show_file(argument, command == "SIZE");
		} else if (command == "DELE") {
			if (const std::string path = changeable(argument); !path.empty())
				done(unlink(path.c_str()) == 0, 250, "Deleted");
		} else if (command == "RMD" || command == "XRMD") {
			if (const std::string path = changeable(argument); !path.empty())
				done(rmdir(path.c_str()) == 0, 250, "Deleted");
		} else if (command == "MKD" || command == "XMKD") {
			if (const std::string path = changeable(argument); !path.empty())
				done(mkdir(path.c_str(), 0755) == 0, 257, "Created");
		} else if (command == "RNFR") {
			struct stat info;
			rename_from_ = changeable(argument);
			if (rename_from_.empty())
				return;
			if (stat(rename_from_.c_str(), &info) == 0)
				reply(350, "Send RNTO");
			else
				rename_from_.clear(), reply(550, "No such file");
		} else if (command == "RNTO") {
			if (rename_from.empty())
				reply(503, "Send RNFR first");
			else if (const std::string path = changeable(argument); !path.empty())
				done(rename(rename_from.c_str(), path.c_str()) == 0, 250, "Renamed");
		} else if (command == "ABOR") {
			listener_.reset();
			reply(226, "Nothing under way");
		} else if (command == "SITE" && server_.settings_.site) {
			const std::optional<std::string> answer = server_.settings_.site(argument);
			answer ? reply(200, *answer) : reply(502, "Not supported");
		} else {
			reply(502, "Not supported");
		}
	}

	FtpServer &server_;
	File control_;
	File listener_;
	sockaddr_in peer_ = {};
	std::string input_, folder_ = "/", user_, rename_from_;
	std::vector<char> buffer_;
	off_t offset_ = 0;
	uint32_t wrong_ = 0;
	bool logged_in_ = false, leaving_ = false;
};

FtpServer::FtpServer(FtpSettings settings) : settings_(std::move(settings)), thread_([this] { run(); }) {}

FtpServer::~FtpServer()
{
	stop_.store(true, std::memory_order_relaxed);
	thread_.join();
}

void FtpServer::run()
{
	if (settings_.on_thread)
		settings_.on_thread();
	while (!stop_) {
		address_ = settings_.address ? settings_.address() : 1;
		if (const File listener = address_ ? listen_on(settings_.port) : File()) {
			listening_ = true;
			accept_clients(listener.get());
			listening_ = false;
		}
		for (int waited = 0; waited < 2000 && !stop_; waited += SLICE_MS)
			std::this_thread::sleep_for(std::chrono::milliseconds(SLICE_MS));
	}
	for (Client &client : list_)
		client.thread.join();
}

// Returns when it has to stop, or when the network went away.
void FtpServer::accept_clients(int listener)
{
	while (!stop_.load(std::memory_order_relaxed)) {
		pollfd item = { listener, POLLIN, 0 };
		const int ready = poll(&item, 1, SLICE_MS);
		for (auto client = list_.begin(); client != list_.end();) {
			if (client->done.load(std::memory_order_acquire)) {
				client->thread.join();
				client = list_.erase(client);
			} else {
				++client;
			}
		}
		if (ready < 0 || item.revents & (POLLERR | POLLNVAL) || (settings_.address && settings_.address() != address_))
			return;
		if (ready == 0)
			continue;
		File control(accept(listener, nullptr, nullptr));
		if (!control)
			return;
		if (list_.size() >= CLIENTS_MAX) {
			constexpr std::string_view FULL = "421 Too many connections\r\n";
			(void)send(control.get(), FULL.data(), FULL.size(), SEND_FLAGS);
			continue;
		}
		Client &client = list_.emplace_back();
		client.thread = std::thread([this, &client, control = std::move(control)]() mutable {
			if (settings_.on_thread)
				settings_.on_thread();
			clients_.fetch_add(1, std::memory_order_relaxed);
			Session(*this, std::move(control)).run();
			clients_.fetch_sub(1, std::memory_order_relaxed);
			client.done.store(true, std::memory_order_release);
		});
	}
}

} // namespace x360
