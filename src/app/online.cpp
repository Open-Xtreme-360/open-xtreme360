// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/launcher.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <netinet/in.h>

#include "app/remote.h"
#include "core/clock.h"
#include "platform/xbox/console.h"
#include "xsdk/net.h"
#include "xsdk/thread.h"

namespace x360 {

// Once a second while there's a network. The date first, as a secure connection fails with a wrong one.
void Launcher::go_online()
{
	const Settings &settings = interface_.settings();
	if (settings.set_clock && !clock_)
		clock_.emplace(set_system_time, [] { (void)xsdk_thread_move(DISK_THREAD); });
	if (settings.set_clock && !clock_->done())
		return;
	cover_loader_->go_online();
	if ((settings.check_updates || settings.auto_update) && !std::exchange(looked_for_update_, true)) {
		updater_->check();
		store_->look();
	}
}

// The zone the user chose, or the console's own.
void Launcher::set_time_zone()
{
	const int zone = interface_.settings().time_zone;
	if (zone == zone_)
		return;
	zone_ = zone;
	setenv("TZ", (zone == Settings::CONSOLES_ZONE ? consoles_zone_ : time_zone_posix(zone)).c_str(), 1);
	tzset();
}

void Launcher::watch_update()
{
	const UpdateStatus update = updater_->status();
	const bool was_ready = interface_.update_ready();
	interface_.set_update(update);
	if (!noted_) {
		if (const auto notes = updater_->notes()) {
			noted_ = true;
			interface_.set_release_notes(notes);
		}
	}
	// With GitHub's words, or with its own if they can't come.
	constexpr uint32_t LONG_ENOUGH = 60 * 12;
	const Settings &settings = interface_.settings();
	const bool looking = (settings.check_updates || settings.auto_update) && update.state <= UpdateStatus::Checking && frame_ < LONG_ENOUGH;
	if (!news_of_.empty() && (noted_ || !looking))
		interface_.show_news_of(std::exchange(news_of_, {}));
	if (!was_ready && interface_.update_ready()) {
		if (interface_.settings().auto_update && !std::exchange(updating_alone_, true))
			updater_->install();
		else
			interface_.say("update_found", { update.version });
	}
	if (update.state != UpdateStatus::Installed || std::exchange(updated_, true))
		return;
	// No one asked for it now, so what they're doing goes on.
	if (updating_alone_)
		interface_.say("update_next_time", { update.version });
	else
		remote.restart = true;
}

void Launcher::watch_downloads(uint32_t frame)
{
	// Once the network is up, and a few times a second from then on.
	constexpr uint32_t OFTEN = 20;
	if (frame % OFTEN)
		return;
	in_addr address;
	if (!servers_asked_ && xsdk_net_address(&address) == 0) {
		servers_->look(interface_.settings().servers);
		servers_asked_ = true;
	}
	const uint32_t changes = servers_->changes();
	if (changes != server_changes_) {
		server_changes_ = changes;
		auto shelf = servers_->shelf();
		if (shelf != shelf_) {
			shelf_ = shelf;
			std::vector<std::string> urls;
			for (const Shelf::Place &place : shelf->servers)
				urls.push_back(place.url);
			cover_loader_->set_servers(std::move(urls));
			for (auto &pictures : art_)
				std::erase_if(pictures, [](const auto &one) { return !one.second.ready && one.first.starts_with("server:"); });
		}
		interface_.set_servers(servers_->list(), std::move(shelf));
	}
	interface_.set_downloads(downloads_->list());
	const uint32_t arrived = downloads_->arrived();
	if (arrived != downloads_arrived_) {
		downloads_arrived_ = arrived;
		scan();
	}
}

} // namespace x360
