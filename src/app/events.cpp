// SPDX-License-Identifier: GPL-3.0-or-later
// What goes to the event log, which who reports a bug sends. In English, as the reports are read by everyone. Never with an
// address, a password or a profile's name.
#include "app/launcher.h"

#include <algorithm>
#include <cstdio>

#include "core/file.h"
#include "xsdk/net.h"

namespace x360 {
namespace {

constexpr const char *UPDATE_ERRORS[] = { "", "no network", "the console's date is wrong", "it isn't signed by the project", "it couldn't be saved" };
constexpr const char *DOWNLOAD_ERRORS[] = { "", "no network", "no space", "there's another one in its place", "it came damaged", "it couldn't be saved", "the server refused it" };

// Empty for what says nothing new.
std::string download_event(const Download &download)
{
	switch (download.state) {
	case Download::Running: return download.speed ? "is coming" : "";
	case Download::Retrying: return "stopped, as the network doesn't answer, and tries again by itself";
	case Download::Paused: return "is paused";
	case Download::Failed: return std::string("failed: ") + DOWNLOAD_ERRORS[download.error];
	case Download::Done: return "is done";
	default: return "";
	}
}

std::string server_event(const GameServer &server)
{
	switch (server.state) {
	case GameServer::Ready: return "answers, with " + std::to_string(server.index ? server.index->games.size() : 0) + " games";
	case GameServer::Unreachable: return "doesn't answer";
	case GameServer::Refused: return "wants another password";
	case GameServer::NotOne: return "isn't a games server";
	default: return "";
	}
}

std::string update_event(const UpdateStatus &update)
{
	switch (update.state) {
	case UpdateStatus::Available: return update.version + " is available";
	case UpdateStatus::Downloading: return update.version + " is coming";
	case UpdateStatus::Installed: return update.version + " is installed";
	case UpdateStatus::Failed: return std::string("failed: ") + UPDATE_ERRORS[update.error];
	default: return "";
	}
}

// How far the plug-in's driver came with it.
std::string driven_event(const ControllerShown &pad)
{
	constexpr uint32_t WORKING = 4, FAILED = 5;
	const uint32_t model = pad.model, stage = pad.stage;
	if (!model)
		return "";
	char text[120];
	const char *const how = stage == FAILED ? "has a part that can't be used"
		: stage < WORKING                   ? "is still being set up, at step"
		: !pad.kind                         ? "was taken out"
		: pad.reports                       ? "works"
											: "was set up, but says nothing";
	snprintf(text, sizeof text, "%04X:%04X %s", static_cast<unsigned>(model >> 16), static_cast<unsigned>(model & 0xFFFF), how);
	return stage < WORKING ? text + (" " + std::to_string(stage + 1)) : text;
}

} // namespace

EventLog &events()
{
	static EventLog log("game:/events.txt");
	return log;
}

// The disk can hold a write up, so the thread that draws doesn't make it.
void Launcher::event(std::string what)
{
	if (worker_)
		worker_->post([what = std::move(what)] { events().add(what); });
	else
		events().add(what);
}

// Only when it's other than the last time.
void Launcher::tell(const std::string &about, const std::string &what)
{
	if (what.empty())
		return;
	std::string &told = told_[about];
	if (told != what)
		event(about + " " + (told = what));
}

// Once a second.
void Launcher::watch_events()
{
	constexpr const char *SCREENS[] = { "Home", "Games", "Apps", "Files", "Plug-ins", "Settings", "Search" };
	static_assert(std::size(SCREENS) == Interface::TAB_COUNT);
	tell("Screen:", SCREENS[interface_.tab()]);
	for (const std::string &said : interface_.take_said())
		event("The screen said: " + said);
	in_addr address = {};
	tell("The network", xsdk_net_address(&address) == 0 ? "is up" : "is down");
	tell("FTP", interface_.settings().ftp ? "is on" : "is off");
	if (plugins_read_) {
		std::string on;
		for (const Plugin &plugin : plugins_on())
			on += (on.empty() ? "" : ", ") + plugin.id + " " + plugin.version;
		tell("Plug-ins on:", on.empty() ? "none" : on);
	}
	tell("The launcher's update", update_event(updater_->status()));
	const PluginStatus store = store_->status();
	tell("The plug-ins'", store.state == PluginStatus::Installing ? "store is installing " + store.id
			: store.state == PluginStatus::Removing               ? "store is removing " + store.id
			: store.error != UpdateStatus::None                   ? std::string("store failed: ") + UPDATE_ERRORS[store.error]
			: store.looked                                        ? "store is ready"
																  : "");
	const std::vector<GameServer> servers = servers_->list();
	for (size_t i = 0; i < servers.size(); i++)
		tell("Games server " + std::to_string(i + 1), server_event(servers[i]));
	for (const Download &download : downloads_->list())
		tell("The download of " + download.game.name, download_event(download));
	// A moment on the way isn't worth a line: only what it's still like after some seconds.
	constexpr int STEADY = 3;
	for (uint32_t i = 0; controllers_ && i < CONTROLLER_PLACES; i++) {
		const std::string now = driven_event(controllers_->pads[i]);
		auto &[was, seconds] = driven_[i];
		seconds = now == was ? seconds + 1 : 0;
		was = now;
		if (seconds == STEADY)
			tell("The plug-in's controller " + std::to_string(i + 1) + ":", now);
	}
}

// A copy for the computer, for who doesn't use FTP.
void Launcher::save_events(const std::string &drive)
{
	worker_->post([brought = brought_, drive] {
		brought->events_saved.put(static_cast<bool>(save_file(drive + "xtreme360-events.txt", load_file("game:/events.txt", 2 * EventLog::BYTES_MAX))));
	});
}

} // namespace x360
