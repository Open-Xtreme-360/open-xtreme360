// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/launcher.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

#include "app/remote.h"
#include "core/file.h"
#include "core/network_kept.h"
#include "core/network_list.h"
#include "core/support.h"
#include "core/theme.h"
#include "platform/xbox/console.h"
#include "platform/xbox/https.h"
#include "platform/xbox/resident.h"
#include "play/network_link.h"
#include "services/assistants.h"
#include "xsdk/log.h"
#include "xsdk/thread.h"

namespace x360 {

constexpr int LEAVING_FRAMES = 30; // for the answer to get to who asked
constexpr size_t LIST_BYTES_MAX = 16 * 1024 * 1024;
constexpr char NETWORK_FOLDER[] = "game:/network", NETWORK_NAME[] = "\\network\\"; // what's kept of the games played over it

// Leaves even if what's ending never does, unless it's told meanwhile that it ended.
static std::shared_ptr<std::atomic<bool>> leave_anyway(Firmware way)
{
	const auto ended = std::make_shared<std::atomic<bool>>(false);
	std::thread([way, ended] {
		constexpr std::chrono::seconds LONGEST(10);
		std::this_thread::sleep_for(LONGEST);
		if (!*ended)
			leave_to_firmware(way);
	}).detach();
	return ended;
}

// Does what the screens ask for, except starting a game.
void Launcher::answer(const Request &request)
{
	start_sounds();
	if (sounds_)
		sounds_->play(request.sound, interface_.settings().sounds);
	if (request.save_settings) {
		save_settings();
		watch_fan();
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
	if (request.list_themes || request.keep_theme || !request.remove_theme.empty()) {
		worker_->post([brought = brought_, keep = request.keep_theme, old = request.remove_theme] {
			if (keep) {
				(void)mkdir(THEMES_FOLDER, 0777);
				(void)save_file(std::string(THEMES_FOLDER) + "/" + keep->file + ".json", write_theme(keep->theme));
			}
			if (!old.empty())
				(void)remove(old.c_str());
			if (!brought->closing)
				brought->themes.put(read_themes(THEMES_FOLDER));
		});
	}
	if (!request.favorite.empty())
		change_game(request.favorite, [](Game &game) { game.favorite = !game.favorite; });
	if (!request.kids_game.empty())
		change_game(request.kids_game, [](Game &game) { game.kids = !game.kids; });
	if (request.kids_all) {
		for (Game &game : library_.games)
			game.kids = *request.kids_all && !is_app(game);
		interface_.set_library(library_.games);
		worker_->save(library_);
	}
	if (request.back_up_saves)
		watch_saves(true);
	if (const auto owner = request.restore_save ? save_owner() : std::nullopt)
		saves_->restore(*owner, request.restore_save->title, request.restore_save->when, request.restore_save->place);
	if (request.list_library)
		interface_.set_library(library_.games);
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
	if (request.check_free_games)
		store_->check_games();
	if (!request.install_plugin.empty())
		store_->install(request.install_plugin);
	if (!request.remove_plugin.empty()) {
		// So that it comes turned off if it's ever installed again.
		interface_.turn_off_plugin(request.remove_plugin);
		save_settings();
		store_->remove(request.remove_plugin);
	}
	if (!request.open_plugin.empty())
		open_plugin(request.open_plugin, request.open_file);
	if (request.games_opened)
		servers_->look_again();
	if (request.look_at_servers)
		servers_->look(interface_.settings().servers);
	if (request.save_profiles && controllers_)
		worker_->save_text(std::string(PLUGINS_FOLDER) + "/" + CONTROLLERS_PLUGIN + "/user-profiles.bin", profiles_file(*controllers_));
	if (request.author_picture && !status_.author)
		cover_loader_->bring(std::string(AUTHOR_PICTURE), 96);
	if (request.try_covers && !request.look_for_covers)
		cover_loader_->try_addresses(library_.games);
	if (request.look_for_covers) {
		cover_loader_->look_in(interface_.settings().covers);
		cover_loader_->try_addresses(library_.games);
		// Those with none are asked for again.
		for (auto &pictures : art_)
			std::erase_if(pictures, [](const auto &one) { return !one.second.ready; });
	}
	if (request.download) {
		downloads_->add(request.download->first, request.download->second);
		// It'll be here whole.
		worker_->post([id = request.download->second.id] { forget_network_game(NETWORK_FOLDER, id); });
	}
	if (request.play_there && !std::exchange(preparing_network_, true))
		prepare_network(request.play_there->first, request.play_there->second);
	if (!request.pause_download.empty())
		downloads_->pause(request.pause_download);
	if (request.pause_downloads) {
		for (const Download &one : downloads_->list()) {
			if (is_active(one))
				downloads_->pause(one.game.id);
		}
	}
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
	if (!request.save_events.empty())
		save_events(request.save_events);
	if (request.cancel_job && runner_)
		runner_->cancel();
	if (request.power != Power::None) {
		// Whatever doesn't end in time, such as a disk that no longer answers, doesn't keep the console on.
		const Firmware way = request.power == Power::Restart ? Firmware::Restart : Firmware::PowerOff;
		const auto ended = request.power == Power::OriginalMenu ? nullptr : leave_anyway(way);
		stop_threads();
		if (std::exchange(fan_now_, 0))
			set_fan(0);
		leave_residents();
		events().end(request.power == Power::OriginalMenu ? "Opening the original menu" : request.power == Power::Restart ? "Restarting the console" : "Turning the console off");
		if (request.power == Power::OriginalMenu)
			(void)launch_original_menu();
		else
			leave_to_firmware(request.power == Power::Restart ? Firmware::Restart : Firmware::PowerOff);
		// It didn't work.
		if (ended)
			*ended = true;
		start_threads();
	}
}

// What an assistant asks for, in JSON.
std::string Launcher::answer_assistant(const std::string &command)
{
	const auto cut = [](const std::string &text) {
		const size_t space = std::min(text.find(' '), text.size());
		return std::pair(text.substr(0, space), text.substr(std::min(space + 1, text.size())));
	};
	const auto [what, rest] = cut(command);
	const auto [action, about] = cut(rest);
	const bool copying = runner_.has_value();
	std::optional<Request> request;
	// What they change isn't kept from a child who can't.
	constexpr std::string_view STILL_ALLOWED[] = { "SETTINGS", "DOWNLOADS", "FIND", "PRESS", "POWER" };
	if (interface_.settings().kids && std::find(std::begin(STILL_ALLOWED), std::end(STILL_ALLOWED), what) == std::end(STILL_ALLOWED))
		return refusal("Kids mode is on. An adult leaves it on the console, with the PIN.");
	if (what == "SETTINGS")
		return interface_.told();
	if (what == "DOWNLOADS")
		return downloads_json(downloads_->list());
	if (what == "FIND")
		return found_json(shelf_ ? *shelf_ : Shelf(), rest);
	if (what == "SET") {
		request = interface_.change(action, about);
	} else if (what == "THEME") {
		request = action == "USE" ? interface_.use_theme(about) : action == "KEEP" ? interface_.keep_theme(about) : action == "REMOVE" ? interface_.remove_theme(about) : interface_.change_theme(rest);
	} else if (what == "SERVER" || what == "COVERS") {
		request = interface_.change_address(what == "SERVER", action == "ADD", about);
	} else if (what == "PLUGIN") {
		request = interface_.change_plugin(action, about);
	} else if (what == "FAVORITE") {
		const auto game = std::find_if(library_.games.begin(), library_.games.end(), [&](const Game &one) { return one.path == about; });
		if (game != library_.games.end())
			request.emplace().favorite = game->favorite == (action == "ON") ? "" : about;
	} else if (what == "DOWNLOAD") {
		const std::vector<Download> all = downloads_->list();
		const bool known = std::any_of(all.begin(), all.end(), [&](const Download &one) { return one.game.id == about && one.state != Download::Done; });
		const auto at = shelf_ ? shelf_->find(about) : std::nullopt;
		if (action == "START" && at && !known)
			request.emplace().download = { shelf_->url(*at), shelf_->source(*at) };
		else if (action == "PAUSE" && known)
			request.emplace().pause_download = about;
		else if (action == "RESUME" && known)
			request.emplace().resume_download = about;
	} else if (what == "PRESS") {
		// Buttons in hexadecimal, one after the other.
		constexpr size_t PRESSES_MAX = 50;
		for (const char *at = rest.c_str();;) {
			char *end = nullptr;
			const unsigned long press = strtoul(at, &end, 16);
			if (end == at || presses_.size() >= PRESSES_MAX)
				break;
			presses_.push_back(static_cast<uint16_t>(press));
			at = end;
		}
		request.emplace();
	} else if (what == "POWER" && copying) {
		return refusal("Files are being copied. Wait for them, or cancel it on the console.");
	} else if (what == "POWER" && (action == "RESTART" || action == "OFF")) {
		request.emplace().power = action == "OFF" ? Power::Off : Power::Restart;
	}
	if (!request)
		return refusal("The launcher didn't accept it.");
	if (request->power != Power::None || !request->open_plugin.empty())
		leaving_ = { *request, LEAVING_FRAMES };
	else
		answer(*request);
	return R"({"ok":true})";
}

void Launcher::watch_assistant()
{
	if (const auto command = remote.asked.take())
		remote.answered.put(answer_assistant(*command));
	// Ending under the Xbox menu freezes the console.
	if (leaving_ && --leaving_->second <= 0 && !menu_open_) {
		const Request request = std::exchange(leaving_, std::nullopt)->first;
		answer(request);
	}
}

// Ends the launcher for another title. Returns only if that one didn't start.
void Launcher::leave_for(const std::string &what, const std::function<std::string()> &launch)
{
	follow_pad();
	stop_threads();
	leave_residents();
	events().end("Opening " + what + ", with controller " + std::to_string(last_pad_ + 1));
	const std::string why = launch();
	xsdk_log_write("start: %s", why.c_str());
	events().add("It didn't open: " + why);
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
	leave_for(game.name + (game.system.empty() ? "" : ", " + game.system), launch);
}

// Everything that can go wrong does before the launcher ends: the server is asked, and the game's first bytes come through
// what the game itself will read through.
void Launcher::prepare_network(const std::string &server, const ServerGame &game)
{
	worker_->post([brought = brought_, server, game] {
		const auto say = [&](const char *what) { brought->network.put({ "", what }); };
		const auto place = network_place(server);
		const HttpAnswer answer = web_get({ url_of(server, game.files), LIST_BYTES_MAX, &brought->closing, nullptr });
		const auto files = parse_server_files(answer.body);
		in_addr address = {};
		addrinfo wanted = {}, *found = nullptr;
		wanted.ai_family = AF_INET;
		if (!place || answer.status != 200 || !files || getaddrinfo(place->host.c_str(), nullptr, &wanted, &found) != 0)
			return say("network_failed");
		address = reinterpret_cast<const sockaddr_in *>(found->ai_addr)->sin_addr;
		freeaddrinfo(found);
		const std::string list = network_list(*files);
		XtremenetList head;
		memcpy(&head, list.data(), sizeof head);
		const uint32_t most = make_network_room(NETWORK_FOLDER, game.id, sha256(answer.body), head.blocks, [] {
			const auto space = read_space("\\Device\\Harddisk0\\Partition1\\");
			return space ? space->free : 0;
		});
		if (!mount_network(*place, address.s_addr, list, own_folder() + NETWORK_NAME + game.id, most))
			return say("network_not_ready");
		const std::string &path = files->back().path;
		FILE *const file = fopen(network_path(path).c_str(), "rb");
		char first[4] = {};
		const bool read = file && fread(first, 1, sizeof first, file) == sizeof first;
		const int error = errno;
		if (file)
			fclose(file);
		const std::string_view kind(first, sizeof first);
		xsdk_log_write("network: %s: %s, errno %d", path.c_str(), read ? "read" : "not read", read ? 0 : error);
		if (!read || (kind != "XEX2" && kind != "CON " && kind != "LIVE" && kind != "PIRS")) {
			release_network();
			return say("network_not_ready");
		}
		brought->network.put({ path, nullptr });
	});
}

void Launcher::start_network(const std::string &path)
{
	// Its time isn't counted, as it isn't one of the library's.
	leave_for("a game from its server, over the network", [path] { return path.starts_with("Content/") ? launch_package("net:/" + path) : launch_xex(network_path(path)); });
	interface_.say("network_not_ready");
}

void Launcher::open_plugin(const std::string &id, const std::string &file)
{
	const std::vector<Plugin> on = plugins_on();
	const auto plugin = std::find_if(on.begin(), on.end(), [&](const Plugin &one) { return one.id == id; });
	if (plugin == on.end() || plugin->program.empty())
		return;
	leave_for("the plug-in " + id, [path = own_folder() + PLUGINS_NAME + id + "\\" + plugin->program, data = plugin_data("", file)] { return launch_plugin(path, data); });
}

} // namespace x360
