// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/ftp.h"

#include <algorithm>
#include <cJSON.h>
#include <chrono>
#include <memory>
#include <poll.h>
#include <sys/socket.h>
#include <utility>

#include "core/kept_file.h"
#include "services/ftp_shared.h"

namespace x360 {
namespace {

constexpr uint32_t CLIENTS_MAX = 6;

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
	cJSON_AddNumberToObject(json.get(), "version", KEPT_VERSION);
	cJSON_AddStringToObject(json.get(), "user", account.user.c_str());
	cJSON_AddStringToObject(json.get(), "password", account.password.c_str());
	const std::unique_ptr<char, void (*)(void *)> text(cJSON_Print(json.get()), cJSON_free);
	return text ? std::string(text.get()) + "\n" : std::string();
}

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
			serve(control.release());
			clients_.fetch_sub(1, std::memory_order_relaxed);
			client.done.store(true, std::memory_order_release);
		});
	}
}

} // namespace x360
