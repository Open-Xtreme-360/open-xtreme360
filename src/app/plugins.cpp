// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/launcher.h"

#include <algorithm>
#include <cstdio>
#include <unistd.h>

#include "ui/assets.h"
#include "core/file.h"
#include "core/playtime.h"
#include "platform/xbox/console.h"
#include "platform/xbox/resident.h"
#include "xsdk/log.h"
#include "xsdk/thread.h"

namespace x360 {
namespace {

// There while the plug-ins that stay loaded start: their ids, a line each. If it's still there the next time, the console
// stopped in the middle.
constexpr char PLUGINS_MARK[] = "game:/plugins.starting";
// Those it stopped on the last time, until they start well.
constexpr char PLUGINS_STOPPED[] = "game:/plugins.stopped";
constexpr int PLUGINS_SURE_SECONDS = 5;

} // namespace

std::vector<Plugin> Launcher::plugins_on() const
{
	const std::vector<std::string> &on = interface_.settings().plugins_on;
	std::vector<Plugin> found;
	std::copy_if(plugins_.begin(), plugins_.end(), std::back_inserter(found),
		[&](const Plugin &plugin) { return std::find(on.begin(), on.end(), plugin.id) != on.end(); });
	return found;
}

// By which the console knows its file.
std::string Launcher::resident_path(const Plugin &plugin) { return own_folder() + PLUGINS_NAME + plugin.id + "\\" + plugin.resident; }

// What a plug-in's program gets as its launch data: a line for each thing, as docs/plugins.md says.
std::string Launcher::plugin_data(const std::string &rom, const std::string &file) const
{
	char accent[8];
	snprintf(accent, sizeof accent, "%06X", static_cast<unsigned>(interface_.theme().accent & 0xFFFFFF));
	return "xtreme360=1\nback=" + std::string(ExLoadedImageName ? ExLoadedImageName : "") + "\nlanguage=" + interface_.language()
		+ "\naccent=" + accent + (rom.empty() ? "" : "\nrom=" + rom) + (file.empty() ? "" : "\nfile=" + file) + "\n";
}



// Loads the plugin that counts play time.
void Launcher::start_resident()
{
	worker_->post([brought = brought_] {
		PluginStops stops;
		if (const std::string starting = load_file(PLUGINS_MARK, 1024); !starting.empty()) {
			stops = judge_stops(starting, load_file(PLUGINS_STOPPED, 1024));
			const auto said = [](std::string ids) { return std::replace(ids.begin(), ids.end(), '\n', ' '), ids; };
			xsdk_log_write("plugins: the console stopped as these started: once %s; again, so turned off: %s", said(stops.once).c_str(), said(stops.off).c_str());
			events().add("The console stopped the last time these plug-ins were starting: " + said(stops.once + stops.off) + (stops.off.empty() ? "" : "and it was the second time, so they're off now: " + said(stops.off)));
			if (stops.once.empty())
				(void)remove(PLUGINS_STOPPED);
			else
				(void)save_file(PLUGINS_STOPPED, stops.once);
			(void)remove(PLUGINS_MARK);
		}
		brought->plugins_stopped.put(stops.off);
		if (brought->closing)
			return;
		release_network();
		XtremepadLink *const loaded = load_resident();
		brought->resident.put({ loaded, load_file(PLAYED_FILE, 1024) });
	});
}

void Launcher::watch_resident()
{
	if (const auto loaded = brought_->resident.take()) {
		resident_ = loaded->first;
		take_play_time(loaded->second);
	}
}

// Before this title ends. They go on, and nothing is left to be sure of.
void Launcher::leave_residents()
{
	for (const ResidentFile &file : residents_)
		hold_resident_plugin(file.path);
	(void)remove(PLUGINS_MARK);
}

// Keeps loaded the plug-ins that want it and are on, and no others.
void Launcher::watch_resident_plugins()
{
	if (!plugins_read_)
		return;
	if (!residents_checked_) {
		const auto stopped = brought_->plugins_stopped.take();
		if (!stopped)
			return;
		residents_checked_ = true;
		for (const Plugin &plugin : plugins_) {
			// One loaded before this title that's off now has to leave.
			if (!plugin.resident.empty())
				residents_.push_back({ plugin.id, resident_path(plugin), "" });
			if (!has_id(*stopped, plugin.id))
				continue;
			interface_.turn_off_plugin(plugin.id);
			interface_.say("plugin_stopped_console", { plugin.name(interface_.language()) });
			save_settings();
		}
	}
	if (const auto refused = brought_->residents_refused.take()) {
		residents_started_ = Clock::now();
		const auto controllers = std::find_if(residents_.begin(), residents_.end(), [](const ResidentFile &file) { return file.id == CONTROLLERS_PLUGIN; });
		controllers_ = controllers == residents_.end() ? nullptr : find_controllers(controllers->path);
		interface_.set_controllers(controllers_);
		for (const Plugin &plugin : plugins_) {
			if (std::find(refused->begin(), refused->end(), plugin.id) != refused->end())
				interface_.say("plugin_not_started", { plugin.name(interface_.language()) });
		}
	}
	if (residents_started_ && Clock::now() - *residents_started_ > std::chrono::seconds(PLUGINS_SURE_SECONDS)) {
		residents_started_.reset();
		worker_->post([] {
			(void)remove(PLUGINS_MARK);
			(void)remove(PLUGINS_STOPPED);
		});
	}
	std::vector<ResidentFile> wanted;
	for (const Plugin &plugin : plugins_on()) {
		if (!plugin.resident.empty())
			wanted.push_back({ plugin.id, resident_path(plugin), plugin.file(plugin.resident)->sha256 });
	}
	if (wanted == residents_)
		return;
	// It may be unloaded from here on.
	controllers_ = nullptr;
	interface_.set_controllers(nullptr);
	worker_->post([brought = brought_, before = std::exchange(residents_, wanted), wanted] {
		const auto in = [](const std::vector<ResidentFile> &list, const ResidentFile &file) { return std::find(list.begin(), list.end(), file) != list.end(); };
		for (const ResidentFile &file : before) {
			const bool stays = std::any_of(wanted.begin(), wanted.end(), [&](const ResidentFile &one) { return one.path == file.path; });
			if (!stays || (!file.sha256.empty() && !in(wanted, file))) {
				events().add("Turning off the plug-in " + file.id);
				events().add("The plug-in " + file.id + (stop_resident_plugin(file.path) ? " is off" : " didn't leave"));
			}
		}
		std::string ids;
		for (const ResidentFile &file : wanted)
			ids += in(before, file) ? "" : file.id + "\n";
		if (brought->closing)
			return;
		if (ids.empty() || !save_file(PLUGINS_MARK, ids))
			return brought->residents_refused.put({});
		std::vector<std::string> refused;
		for (const ResidentFile &file : wanted) {
			if (in(before, file))
				continue;
			const std::string local = std::string(PLUGINS_FOLDER) + "/" + file.id + "/" + file.path.substr(file.path.find_last_of('\\') + 1);
			events().add("Starting the plug-in " + file.id);
			const bool whole = sha256(load_file(local, 32 * 1024 * 1024)) == file.sha256, started = whole && load_resident_plugin(file.path);
			events().add("The plug-in " + file.id + (started ? " started" : whole ? " didn't start" : " isn't as it was installed, so it wasn't started"));
			if (!started)
				refused.push_back(file.id);
		}
		brought->residents_refused.put(std::move(refused));
	});
}

// What was played since the launcher last ran: from the plugin, or from the file it keeps if the console was turned off.
void Launcher::take_play_time(const std::string &kept)
{
	std::optional<Played> played;
	if (resident_ && resident_->play_state != XTREMEPAD_IDLE) {
		played = { resident_->game, resident_->play_seconds };
		resident_->play_state = XTREMEPAD_IDLE;
	} else {
		played = parse_played(kept);
	}
	worker_->post([] { (void)remove(PLAYED_FILE); });
	if (!played)
		return;
	log("played: " + played->path + ": " + std::to_string(played->seconds) + " s");
	event("Back from the game, after " + std::to_string(played->seconds / 60) + " min");
	if (const uint32_t minutes = minutes_played(played->seconds))
		change_game(played->path, [minutes](Game &game) { game.play_minutes += minutes; });
}

void Launcher::watch_plugins()
{
	interface_.set_plugin_status(store_->status());
	const uint32_t changes = store_->changes();
	if (changes == plugin_changes_)
		return;
	plugin_changes_ = changes;
	for (const Plugin &plugin : plugins_)
		forget_cover(plugin_face(plugin).path);
	plugins_ = store_->installed();
	plugins_read_ = true;
	interface_.set_plugins(plugins_, store_->available());
	std::vector<FreeGame> games = store_->games();
	if (!games.empty() && !std::exchange(free_games_asked_, true)) {
		worker_->post([brought = brought_] {
			const std::string_view file = assets::free_games();
			if (auto picture = make_plain({ reinterpret_cast<const uint8_t *>(file.data()), file.size() }))
				brought->free_games.put(std::move(*picture));
		});
	}
	interface_.set_free_games(std::move(games));
	if (interface_.settings().auto_update && store_->status().looked && !std::exchange(plugins_updated_, true)) {
		for (const std::string &id : interface_.plugins_to_update())
			store_->install(id);
	}
	if (!scanned_.empty())
		scan();
}

} // namespace x360
