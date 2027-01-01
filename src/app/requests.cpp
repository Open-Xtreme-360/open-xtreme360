// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/launcher.h"

#include <algorithm>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

#include "app/remote.h"
#include "core/file.h"
#include "core/theme.h"
#include "platform/xbox/resident.h"
#include "xsdk/log.h"
#include "xsdk/thread.h"

namespace x360 {

// Does what the screens ask for, except starting a game.
void Launcher::answer(const Request &request)
{
	if (request.save_settings) {
		save_settings();
		// Emulators come and go with their games.
		if (const std::vector<std::string> &on = interface_.settings().plugins_on; on != plugins_were_on_) {
			plugins_were_on_ = on;
			if (!scanned_.empty())
				scan();
		}
		if (interface_.settings().ftp && !ftp_)
			start_ftp();
		else if (!interface_.settings().ftp && ftp_)
			// Closing it waits for its threads.
			worker_->post([server = std::exchange(ftp_, nullptr)]() mutable { server.reset(); });
	}
	if (request.save_theme)
		worker_->save_text(THEME_FILE, write_theme(interface_.theme()), [](const std::string &text) { return write_theme(parse_theme(text)); });
	if (!request.favorite.empty())
		change_game(request.favorite, [](Game &game) { game.favorite = !game.favorite; });
	if (request.new_password) {
		new_password();
		ftp_.reset();
		start_ftp();
	}
	if (request.check_update)
		updater_->check();
	if (request.install_update)
		updater_->install();
	if (request.look_for_plugins)
		store_->look();
	if (!request.install_plugin.empty())
		store_->install(request.install_plugin);
	if (!request.remove_plugin.empty()) {
		// So that it comes turned off if it's ever installed again.
		interface_.turn_off_plugin(request.remove_plugin);
		save_settings();
		store_->remove(request.remove_plugin);
	}
	if (!request.open_plugin.empty())
		open_plugin(request.open_plugin);
	if (request.look_at_servers)
		servers_->look(interface_.settings().servers);
	if (request.save_profiles && controllers_)
		worker_->save_text(std::string(PLUGINS_FOLDER) + "/" + CONTROLLERS_PLUGIN + "/user-profiles.bin", profiles_file(*controllers_));
	if (request.try_covers && !request.look_for_covers)
		cover_loader_->try_addresses(library_.games);
	if (request.look_for_covers) {
		cover_loader_->look_in(interface_.settings().covers);
		cover_loader_->try_addresses(library_.games);
		// Those with none are asked for again.
		for (auto &pictures : art_)
			std::erase_if(pictures, [](const auto &one) { return !one.second.ready; });
	}
	if (request.download)
		downloads_->add(request.download->first, request.download->second);
	if (!request.pause_download.empty())
		downloads_->pause(request.pause_download);
	if (!request.resume_download.empty())
		downloads_->resume(request.resume_download);
	if (!request.remove_download.empty())
		downloads_->remove(request.remove_download);
	if (request.check_memory)
		remote.check = 1;
	if (request.sign_in)
		(void)XamShowSigninUI(1, 0);
	for (const auto &[side, folder] : request.list) {
		worker_->post([brought = brought_, side, folder] {
			if (!brought->closing)
				brought->folders[side].put({ folder, list_entries(folder) });
		});
	}
	if (!request.find.empty()) {
		worker_->post([brought = brought_, drive = request.find] {
			std::vector<Game> games = find_games(drive, &brought->closing);
			if (!brought->closing)
				brought->found.put({ drive, std::move(games) });
		});
	}
	if (request.job && !runner_) {
		job_started_ = Clock::now();
		runner_.emplace(*request.job, [] { (void)xsdk_thread_move(DISK_THREAD); });
	}
	if (request.list_images) {
		std::vector<std::string> folders = { COVERS_FOLDER };
		for (const std::string &root : scanned_) {
			folders.push_back(root);
			folders.push_back(root + "Covers");
		}
		worker_->post([brought = brought_, folders = std::move(folders)] { brought->images.put(list_images(folders)); });
	}
	if (request.cover) {
		const auto game = std::find_if(library_.games.begin(), library_.games.end(), [&](const auto &one) { return one.path == request.cover->first; });
		if (game != library_.games.end()) {
			worker_->post([brought = brought_, game = Game(*game), image = request.cover->second] {
				(void)mkdir(COVERS_FOLDER, 0777);
				if (!set_cover(COVERS_FOLDER, game, image))
					xsdk_log_write("cover: %s can't be used", image.c_str());
				brought->new_cover.put(game.path);
			});
		}
	}
	if (request.cancel_job && runner_)
		runner_->cancel();
	if (request.power != Power::None) {
		stop_threads();
		leave_residents();
		if (request.power == Power::OriginalMenu)
			(void)launch_original_menu();
		else
			leave_to_firmware(request.power == Power::Restart ? Firmware::Restart : Firmware::PowerOff);
		// It didn't work.
		start_threads();
	}
}

// Ends the launcher for another title. Returns only if that one didn't start.
void Launcher::leave_for(const std::function<std::string()> &launch)
{
	stop_threads();
	leave_residents();
	xsdk_log_write("start: %s", launch().c_str());
	if (resident_) {
		resident_->play_state = XTREMEPAD_IDLE;
	}
	for (const ResidentFile &file : residents_)
		release_resident_plugin(file.path);
	interface_.set_library(library_.games);
	start_threads();
}

void Launcher::start(const Game &game)
{
	std::function<std::string()> launch = [&game] { return game.kind == GameKind::Folder ? launch_xex(game.path) : launch_package(game.path); };
	if (game.kind == GameKind::Rom) {
		std::string program;
		for (const Plugin &plugin : plugins_on()) {
			for (const RomSystem &system : plugin.systems) {
				if (system.name == game.system)
					program = own_folder() + PLUGINS_NAME + plugin.id + "\\" + system.program;
			}
		}
		if (program.empty())
			return interface_.say("plugin_needed");
		launch = [program, data = plugin_data(game.path)] { return launch_plugin(program, data); };
	}
	change_game(game.path, [](Game &played) { played.last_played = time(nullptr); });
	if (resident_ && game.path.size() < sizeof resident_->game) {
		const std::string file = own_folder() + PLAYED_NAME;
		snprintf(resident_->play_file, sizeof resident_->play_file, "%s", file.c_str());
		snprintf(resident_->game, sizeof resident_->game, "%s", game.path.c_str());
		resident_->play_seconds = 0;
		resident_->play_state = XTREMEPAD_ARMED;
	}
	leave_for(launch);
}

void Launcher::open_plugin(const std::string &id)
{
	const std::vector<Plugin> on = plugins_on();
	const auto plugin = std::find_if(on.begin(), on.end(), [&](const Plugin &one) { return one.id == id; });
	if (plugin == on.end() || plugin->program.empty())
		return;
	leave_for([path = own_folder() + PLUGINS_NAME + id + "\\" + plugin->program, data = plugin_data("")] { return launch_plugin(path, data); });
}

} // namespace x360
