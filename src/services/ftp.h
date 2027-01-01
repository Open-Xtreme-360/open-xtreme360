// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace x360 {

struct FtpAccount {
	std::string user;
	std::string password;
};

// Nothing unless both are there, printable and of a sane length: there's no access without a password.
std::optional<FtpAccount> parse_ftp_account(std::string_view text);
std::string write_ftp_account(const FtpAccount &account);

struct FtpDrive {
	std::string name; // the folder it shows as at the top
	std::string root; // where it really is, with its closing slash
};

struct FtpTransfer {
	bool upload = false;
	bool complete = false;
	uint64_t bytes = 0;
	uint32_t total_ms = 0;
	uint32_t disk_ms = 0; // of the total; the rest went to the network
};

struct FtpSettings {
	FtpAccount account;
	std::vector<FtpDrive> drives; // nothing outside them can be reached
	uint16_t port = 21;
	// Runs first on each of the server's threads, to place it on a processor.
	void (*on_thread)() = nullptr;
	// The device's address, 0 while it has none. The server opens once there's one, and again when it changes, as Wi-Fi
	// can take longer to connect than the launcher to start. Without it, the server opens at once.
	std::function<uint32_t()> address = {};
	// Gets what follows SITE from someone logged in, on a server's thread. False if it isn't a command.
	std::function<std::optional<std::string>(std::string_view)> site = {};
	// Told of each file that went through, on a server's thread.
	void (*on_transfer)(const FtpTransfer &transfer) = nullptr;
};

// An FTP server with passive transfers only, each client on a thread of its own. It waits for the network if there's
// none yet. Nothing listens once it's destroyed.
class FtpServer {
public:
	explicit FtpServer(FtpSettings settings);
	// Cuts any transfer short.
	~FtpServer();
	FtpServer(const FtpServer &) = delete;
	FtpServer &operator=(const FtpServer &) = delete;

	bool listening() const { return listening_.load(std::memory_order_relaxed); }
	uint32_t clients() const { return clients_.load(std::memory_order_relaxed); }
	uint64_t bytes_received() const { return received_.load(std::memory_order_relaxed); }
	uint64_t bytes_sent() const { return sent_.load(std::memory_order_relaxed); }

private:
	class Session;
	struct Client {
		std::atomic<bool> done = false;
		std::thread thread;
	};

	void run();
	void accept_clients(int listener);
	void serve(int control); // closes it at the end

	const FtpSettings settings_;
	std::atomic<bool> stop_ = false;
	std::atomic<bool> listening_ = false;
	uint32_t address_ = 0; // the listening thread's alone
	std::atomic<uint32_t> clients_ = 0;
	std::atomic<uint64_t> received_ = 0;
	std::atomic<uint64_t> sent_ = 0;
	std::list<Client> list_; // the listening thread's alone
	std::thread thread_;     // last, as it uses all of the above
};

} // namespace x360
