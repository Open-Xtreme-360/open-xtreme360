// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/launcher.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

#include "app/remote.h"
#include "core/file.h"
#include "imgui.h"
#include "imgui_impl_xsdk.h"
#include "platform/xbox/console.h"
#include "platform/xbox/hard_drive.h"
#include "platform/xbox/https.h"
#include "ui/assets.h"
#include "ui/canvas.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/net.h"
#include "xsdk/present.h"
#include "xsdk/thread.h"

#ifdef XTREME360_DEV
#include "platform/xbox/memory_map.h"
#endif

namespace x360 {
namespace {

constexpr char ACCOUNT_FILE[] = "game:/ftp.json";
constexpr char LIBRARY_FILE[] = "game:/library.json";
constexpr char PROFILE_FILE[] = "game:/profile.txt";
constexpr char DOWNLOADS_FOLDER[] = "Xtreme360/downloads"; // where the games go too, wherever this is
constexpr char CATALOG_URL[] = "https://raw.githubusercontent.com/Open-Xtreme-360/open-xtreme360/main/plugins/catalog.json";
constexpr char PROGRAM_FILE[] = "game:/default.xex", PREVIOUS_FILE[] = "game:/previous.xex";
constexpr char RELEASES_URL[] = "https://api.github.com/repos/Open-Xtreme-360/open-xtreme360/releases?per_page=10";
constexpr char FREE_GAMES_FOLDER[] = "Roms";
constexpr char INTERNAL_FOLDER[] = "xtmu:/Xtreme360";
constexpr char INTERNAL_CHECK[] = "xtmu:/Xtreme360/check";
constexpr char HARD_DRIVE_CHECK[] = "hdd:/Xtreme360/check";
constexpr uint64_t CHECK_BYTES = 64 * 1024 * 1024;
constexpr uint32_t STALL_MS = 500;
constexpr uint32_t INTERNET_THREAD = 3; // with the sums that check what comes
constexpr int READINGS_SECONDS = 2;
// How long after the last file sent over FTP to look for new games.
constexpr int64_t QUIET_SECONDS = 5;

std::string rewrite_account(const std::string &text)
{
	const auto account = parse_ftp_account(text);
	return account ? write_ftp_account(*account) : "";
}

} // namespace

std::vector<LanguageFile> languages()
{
	return { { "en", parse_language(assets::lang_en()) }, { "pt-BR", parse_language(assets::lang_pt_br()) }, { "es", parse_language(assets::lang_es()) } };
}

static const char *consoles_language()
{
	switch (xsdk_system_language()) {
	case XSDK_LANGUAGE_PORTUGUESE: return "pt-BR";
	case XSDK_LANGUAGE_SPANISH: return "es";
	default: return "en";
	}
}

Launcher::Launcher() : Launcher(load_kept(THEME_FILE, KEPT_BYTES_MAX), load_kept(SETTINGS_FILE, KEPT_BYTES_MAX)) {}

Launcher::Launcher(const KeptFile &theme, const KeptFile &settings)
	: interface_(parse_theme(theme.text), languages(), consoles_language(),
		  parse_settings(settings.text))
{
	const KeptFile library = load_kept(LIBRARY_FILE, LIBRARY_BYTES_MAX), account = load_kept(ACCOUNT_FILE, KEPT_BYTES_MAX);
	library_ = parse_library(library.text);
	interface_.set_library(library_.games);
	// Home's, before anything else asks the disk for something, so that they're there by the first frame.
	start_covers();
	const std::vector<Game> &recent = interface_.recent();
	for (size_t i = 0; i < recent.size(); i++)
		(void)art(recent[i], i ? Art::Cover : Art::Wide);
	internal_memory_ = mount_internal_memory();
	bad_memory_ = internal_memory_ && has_bad_storage(INTERNAL_CHECK);
	status_.version = XTREME360_VERSION;
	status_.art = [this](const Game &game, Art kind) { return art(game, kind); };
	status_.blurred_art = [this](const Game &game) { return blurred_art(game); };
	const auto known = parse_ftp_account(account.text);
	if (known)
		account_ = *known;
	start_threads();
	if (!known) {
		new_password();
		start_ftp();
	}
	recover(theme, THEME_FILE, [](const std::string &text) { return write_theme(parse_theme(text)); });
	recover(settings, SETTINGS_FILE, [](const std::string &text) { return write_settings(parse_settings(text)); });
	recover(account, ACCOUNT_FILE, rewrite_account);
	if (library.recovered) {
		worker_->save(library_);
		brought_->recovered.put(true);
	}
	look_after_kept_files();
	// Not the first time it ever opens: all of it is new then.
	const auto running = parse_version(XTREME360_VERSION), seen = parse_version(interface_.settings().news_seen);
	if (running && (!seen || *running > *seen)) {
		const std::string version = std::to_string((*running)[0]) + "." + std::to_string((*running)[1]) + "." + std::to_string((*running)[2]);
		if (known) {
			news_of_ = version;
		} else {
			interface_.set_news_seen(version);
			save_settings();
		}
	}
}

// Puts a lost file back where it was.
void Launcher::recover(const KeptFile &file, const char *name, Rewrite rewrite)
{
	if (!file.recovered)
		return;
	worker_->save_text(name, rewrite(file.text), rewrite);
	brought_->recovered.put(true);
}

void Launcher::save_settings()
{
	worker_->save_text(SETTINGS_FILE, write_settings(interface_.settings()), [](const std::string &text) { return write_settings(parse_settings(text)); });
}

// Brings back what's the user's in the plug-ins, if it's gone, and takes a snapshot of everything if it's time. And finds the
// user's themes, as an assistant may ask for one before the screen does.
void Launcher::look_after_kept_files()
{
	worker_->post([brought = brought_] {
		brought->themes.put(read_themes(THEMES_FOLDER));
		const std::string backup = std::string(OWN_FOLDER) + BACKUP_FOLDER;
		// In a snapshot they're called browser.user-favorites.txt.
		constexpr char USERS[] = "user-";
		for (const std::string &name : snapshot_names(backup)) {
			const size_t dot = name.find(std::string(".") + USERS);
			if (dot == std::string::npos)
				continue;
			const std::string folder = std::string(PLUGINS_FOLDER) + "/" + name.substr(0, dot), path = folder + "/" + name.substr(dot + 1);
			if (!load_file(folder + "/plugin.json", KEPT_BYTES_MAX).empty() && load_file(path, KEPT_BYTES_MAX).empty()) {
				const std::string copy = load_kept(path, KEPT_BYTES_MAX).text;
				if (save_file(path, copy.empty() ? from_snapshots(backup, name, KEPT_BYTES_MAX) : copy))
					brought->recovered.put(true);
			}
		}
		std::vector<SnapshotFile> files = { { SETTINGS_FILE, "" }, { THEME_FILE, "" }, { LIBRARY_FILE, "" }, { ACCOUNT_FILE, "" }, { PROFILE_FILE, "" } };
		for (const FileEntry &plugin : list_entries(PLUGINS_FOLDER)) {
			if (!plugin.folder || plugin.name.ends_with(".new"))
				continue;
			for (const FileEntry &file : list_entries(join_path(PLUGINS_FOLDER, plugin.name))) {
				if (file.name.starts_with(USERS) && !file.name.ends_with(".copy"))
					files.push_back({ join_path(join_path(PLUGINS_FOLDER, plugin.name), file.name), plugin.name + "." + file.name });
			}
		}
		if (take_snapshot(backup, files, XTREME360_VERSION, time(nullptr)))
			xsdk_log_write("backup: a new snapshot of %u files", static_cast<unsigned>(files.size()));
	});
}

// Digits only, as it's typed on a computer.
void Launcher::new_password()
{
	uint64_t random = 0;
	if (getentropy(&random, sizeof random) != 0)
		return;
	char password[16];
	snprintf(password, sizeof password, "%08u", static_cast<unsigned>(random % 100000000));
	account_ = { "xtreme", password };
	worker_->save_text(ACCOUNT_FILE, write_ftp_account(account_), rewrite_account);
}

void Launcher::scan()
{
	std::vector<std::string> folders, packages, roms;
	for (const std::string &root : scanned_) {
		for (const char *const folder : { "Games", "Apps", "Emulators", "Homebrew", "Tools" })
			folders.push_back(root + folder);
		packages.push_back(root + "Content/0000000000000000");
		roms.push_back(root + "Roms");
	}
	std::vector<RomSystem> systems;
	plugins_were_on_ = interface_.settings().plugins_on;
	for (const Plugin &plugin : plugins_on())
		systems.insert(systems.end(), plugin.systems.begin(), plugin.systems.end());
	worker_->scan({ std::move(folders), std::move(packages), std::move(roms), std::move(systems) });
}

void Launcher::start_covers()
{
	if (!cover_loader_)
		cover_loader_.emplace(COVERS_FOLDER, [] { (void)xsdk_thread_move(DISK_THREAD); }, web_get, interface_.settings().covers, [] { (void)xsdk_thread_move(SPARE_THREAD); });
}

void Launcher::start_threads()
{
	brought_ = std::make_shared<Brought>();
	reading_ = false;
	avatar_wanted_ = avatar_of_ != 0;
	avatar_busy_ = false;
	drawn_avatar_.reset();
	scanned_.clear();
	start_covers();
	// Started from another file, such as the previous version, that one isn't what's replaced.
	const bool usual = std::string_view(ExLoadedImageName ? ExLoadedImageName : "").ends_with("\\default.xex");
	updater_.emplace(UpdateSettings{ XTREME360_VERSION, RELEASES_URL, std::string(assets::update_key()), PROGRAM_FILE,
		usual ? PREVIOUS_FILE : "", https_get, [] { (void)xsdk_thread_move(INTERNET_THREAD); } });
	std::string catalog = CATALOG_URL, key(assets::update_key());
	Fetch fetch = https_get;
#ifdef XTREME360_DEV
	// A catalog that isn't published yet, to try it: its address, and the key it's signed with beside it.
	if (const std::string other = load_file("game:/dev-catalog", 300); !other.empty()) {
		catalog = other;
		key = load_file("game:/dev-catalog.pem", 4096);
		fetch = web_get;
	}
#endif
	store_.emplace(PluginSettings{ PLUGINS_FOLDER, XTREME360_VERSION, catalog, key, fetch,
		[] { (void)xsdk_thread_move(INTERNET_THREAD); }, hard_drive() + FREE_GAMES_FOLDER });
	plugin_changes_ = 0;
	servers_.emplace(web_get, [] { (void)xsdk_thread_move(INTERNET_THREAD); });
	server_changes_ = downloads_arrived_ = 0;
	servers_asked_ = false;
	DownloadSettings downloads;
	downloads.drive = hard_drive();
	downloads.folder = hard_drive() + DOWNLOADS_FOLDER;
	downloads.pull = open_pull();
	downloads.fetch = web_get;
	downloads.free_bytes = [](const std::string &) {
		const auto space = read_space("\\Device\\Harddisk0\\Partition1\\");
		return space ? space->free : 0;
	};
	downloads.on_thread = [] { (void)xsdk_thread_move(INTERNET_THREAD); };
	downloads_.emplace(std::move(downloads));
	saves_.emplace(SaveBackup::Settings{ web_get, open_pull(), open_push(), [] { (void)xsdk_thread_move(INTERNET_THREAD); } });
	saves_of_ = {};
	saves_from_.reset();
	saves_changes_ = 0;
	worker_.emplace(LIBRARY_FILE, [] { (void)xsdk_thread_move(DISK_THREAD); });
	start_sounds();
	start_ftp();
}

// Ends the last save too, so what's started next finds the console to itself.
void Launcher::stop_threads()
{
	brought_->closing = true;
#ifdef XTREME360_DEV
	while (remote.stuck)
		std::this_thread::sleep_for(std::chrono::seconds(1));
#endif
	sounds_.reset();
	cover_loader_.reset();
	updater_.reset();
	store_.reset();
	servers_.reset();
	downloads_.reset();
	saves_.reset();
	runner_.reset();
	worker_.reset();
	checker_.reset();
	ftp_.reset();
	if (fan_now_ && fan_now_ < FAN_IN_GAMES)
		set_fan(fan_now_ = 0);
}

void Launcher::start_sounds()
{
	if (interface_.settings().sounds == SoundStyle::Off)
		sounds_.reset();
	else if (!sounds_)
		sounds_.emplace(SPARE_THREAD);
}

// Tells the fan what's chosen, unless it's too hot for that or there's no telling.
void Launcher::watch_fan()
{
	const bool rested = fan_rests_;
	const int chosen = interface_.settings().fan;
	const Heat heat = status_.heat.value_or(Heat{});
	const int wanted = status_.heat ? fan_for(chosen, std::max({ heat.cpu, heat.gpu, heat.memory }), fan_rests_) : 0;
	if (fan_rests_ && !rested)
		interface_.say("fan_hot");
	if (wanted == fan_now_)
		return;
	fan_now_ = wanted;
	tell("The fan:", wanted ? std::to_string(wanted) + "%" : "the console's own control");
	worker_->post([wanted] { set_fan(wanted); });
}

// Shows a change to one game at once and saves it.
void Launcher::change_game(const std::string &path, const std::function<void(Game &)> &change)
{
	const auto game = std::find_if(library_.games.begin(), library_.games.end(), [&](const Game &g) { return g.path == path; });
	if (game == library_.games.end())
		return;
	change(*game);
	interface_.set_library(library_.games);
	worker_->save(library_);
}

// A write to the log can wait a quarter of a second for the disk, so the thread that draws doesn't make it.
void Launcher::log(std::string text)
{
	if (!text.empty())
		worker_->post([text = std::move(text)] { xsdk_log_write("%s", text.c_str()); });
}

void Launcher::log_stall(uint32_t frame, uint32_t waited_ms)
{
	XsdkPresentStats shown;
	XsdkGpuStats gpu;
	xsdk_present_stats(&shown);
	xsdk_gpu_stats(&gpu);
	char text[200];
	snprintf(text, sizeof text, "stall: frame %u waited %u ms; %u shown, %u of the Xbox menu's, %u drawn by it, fence %08X, landed %08X",
		static_cast<unsigned>(frame), static_cast<unsigned>(waited_ms), static_cast<unsigned>(shown.flips),
		static_cast<unsigned>(shown.system_frames), static_cast<unsigned>(gpu.system_draws), static_cast<unsigned>(gpu.swap_fence),
		static_cast<unsigned>(gpu.swap_fence_landed));
	log(text);
	event("The screen has been stopped for " + std::to_string(waited_ms / 1000) + " s" + (menu_open_ ? ", under the Xbox menu" : ""));
}

// The Xbox menu, or a dialog of the console's, opening and closing, and profiles signing in and out.
void Launcher::watch_menu(uint32_t frame)
{
	constexpr uint32_t XN_SYS_UI = 9, XN_SYS_SIGNIN_CHANGED = 10;
	uint32_t id = 0, open = 0;
	while (system_events_ && XNotifyGetNext(system_events_, 0, &id, &open)) {
		if (id == XN_SYS_SIGNIN_CHANGED)
			profile_changed_ = true;
		if (id != XN_SYS_UI)
			continue;
		menu_open_ = open;
		log("menu: " + std::string(open ? "opened" : "closed") + " at frame " + std::to_string(frame));
		event(open ? "The Xbox menu, or a window of it, opened" : "The Xbox menu closed");
	}
}

// One folder at a time, and what they add up to shows and is saved once at the end.
void Launcher::measure_next()
{
	if (to_measure_.empty()) {
		interface_.set_library(library_.games);
		worker_->save(library_);
		return;
	}
	worker_->measure(std::move(to_measure_.back().first), to_measure_.back().second);
	to_measure_.pop_back();
}

// What the other threads finished.
void Launcher::take_results()
{
	if (auto scanned = worker_->take_scan()) {
		library_ = merge_library(std::move(*scanned), library_);
		interface_.set_library(library_.games);
		worker_->save(library_);
		to_measure_.clear();
		// All of them each time, as a folder may have changed since. What a title installed goes with only one of its discs.
		std::set<std::pair<std::string, uint32_t>> titles;
		for (const Game &game : library_.games) {
			if (game.kind != GameKind::Rom || !game.size_bytes)
				to_measure_.emplace_back(game, titles.emplace(game.path.substr(0, game.path.find('/')), game.title_id).second);
		}
		// Those with no size yet first.
		std::stable_partition(to_measure_.begin(), to_measure_.end(), [](const auto &one) { return one.first.size_bytes != 0; });
		if (!to_measure_.empty())
			measure_next();
		std::vector<Game> all = library_.games;
		all.insert(all.end(), library_.away.begin(), library_.away.end());
		std::transform(plugins_.begin(), plugins_.end(), std::back_inserter(all), plugin_face);
		cover_loader_->prepare_ahead(all, [] { (void)xsdk_thread_move(SPARE_THREAD); });
		log("library: " + std::to_string(library_.games.size()) + " games");
		tell("Games and apps on the console:", std::to_string(library_.games.size()));
	}
	if (const auto measured = worker_->take_measure()) {
		const auto game = std::find_if(library_.games.begin(), library_.games.end(), [&](const Game &g) { return g.path == measured->first; });
		if (game != library_.games.end() && measured->second)
			game->size_bytes = measured->second;
		measure_next();
	}
	if (auto readings = brought_->readings.take()) {
		reading_ = false;
		interface_.set_drives(readings->drives);
		save_places_.clear();
		for (const Drive &drive : readings->drives) {
			// What tells a drive apart from another in the same port is its size.
			if (drive.kind != Drive::System && !drive.unreadable && !console_mark_.empty())
				save_places_.push_back({ drive.root, drive.kind == Drive::HardDrive ? console_mark_ : drive_mark(console_mark_, drive.kind == Drive::Internal ? 0 : drive.total_bytes) });
		}
		// Two of the same size can't be told apart, so only the first is copied.
		for (size_t i = 0; i < save_places_.size(); i++) {
			const auto same = [&, mark = save_places_[i].mark](const SavePlace &one) { return &one != &save_places_[i] && one.mark == mark; };
			save_places_.erase(std::remove_if(save_places_.begin() + static_cast<std::ptrdiff_t>(i) + 1, save_places_.end(), same), save_places_.end());
		}
		std::vector<std::string> roots;
		for (const Drive &drive : readings->drives) {
			if (drive.kind != Drive::Internal && drive.kind != Drive::System && !drive.unreadable)
				roots.push_back(drive.root);
		}
		if (roots != scanned_) {
			scanned_ = std::move(roots);
			// Until the plug-ins are known, other consoles' games would look gone.
			if (plugin_changes_)
				scan();
		}
		status_.heat = readings->heat;
		watch_fan();
		if (readings->memory) {
			status_.memory_total = readings->memory->total;
			status_.memory_used = readings->memory->used;
		}
	}
	if (const auto disc = brought_->disc.take()) {
		reading_disc_ = false;
		constexpr DiscDrive SHOWN[] = { DiscDrive::Empty, DiscDrive::Disc, DiscDrive::Open };
		status_.disc = *disc == Disc::Unknown ? std::nullopt : std::optional(SHOWN[static_cast<int>(*disc) - 1]);
	}
	if (const auto health = brought_->drive_health.take()) {
		constexpr const char *STATES[] = { "good", "worn", "about to fail" };
		tell("The hard drive:", std::string(STATES[health->state]) + ", " + std::to_string(health->moved_sectors) + " sectors moved, "
			+ std::to_string(health->unreadable_sectors) + " unreadable");
		if (interface_.set_drive_health(*health))
			save_settings();
	}
	for (int side = 0; side < 2; side++) {
		if (auto folder = brought_->folders[side].take())
			interface_.set_folder(side, folder->first, std::move(folder->second));
	}
	if (auto found = brought_->found.take())
		interface_.set_found(found->first, std::move(found->second));
	if (auto achievements = brought_->achievements.take())
		interface_.set_achievements(std::move(*achievements));
	if (const auto images = brought_->images.take())
		interface_.set_images(*images);
	if (auto themes = brought_->themes.take())
		interface_.set_themes(std::move(*themes));
	if (brought_->recovered.take())
		interface_.say("kept_recovered");
	if (const auto saved = brought_->events_saved.take())
		interface_.say(*saved ? "events_saved" : "events_not_saved");
	if (const auto path = brought_->new_cover.take())
		forget_cover(*path);
	if (runner_) {
		const FileProgress progress = runner_->progress();
		interface_.set_progress(progress);
		if (progress.finished) {
			log("files: " + progress.name + ": error " + std::to_string(static_cast<int>(progress.error)) + ", "
				+ std::to_string(progress.done >> 20) + " MB in " + std::to_string(static_cast<int>(milliseconds_since(job_started_))) + " ms");
			constexpr const char *ENDED[] = { "done", "no space", "there's another one in its place", "it's protected", "it couldn't be read", "it couldn't be written", "it came damaged", "cancelled" };
			event(std::string("Files: ") + ENDED[static_cast<int>(progress.error)]);
			runner_.reset();
			scan();
		}
	}
	if (const int wanted = remote.check.exchange(0); wanted && !checker_) {
		if (wanted == 1)
			(void)mkdir(INTERNAL_FOLDER, 0777);
		check_started_ = Clock::now();
		checking_internal_ = wanted == 1;
		checker_.emplace(wanted == 1 ? INTERNAL_CHECK : HARD_DRIVE_CHECK, CHECK_BYTES, [] { (void)xsdk_thread_move(DISK_THREAD); });
	}
	if (const auto check = checker_ ? checker_->result() : std::nullopt) {
		log("storage check: " + std::to_string(check->bytes >> 20) + " MB in " + std::to_string(static_cast<int>(milliseconds_since(check_started_)))
			+ " ms, " + std::to_string(check->bad_files) + " bad files" + (check->complete ? "" : ", cut short"));
		event((checking_internal_ ? "The internal memory's check: " : "The hard drive's check: ") + std::to_string(check->bad_files) + " bad files" + (check->complete ? "" : ", cut short"));
		checker_.reset();
		if (checking_internal_ && (check->complete || check->bad_files))
			bad_memory_ = check->bad_files > 0;
	}
}

// The profile signed in, on the first server that takes saves.
std::optional<SaveOwner> Launcher::save_owner() const
{
	if (!avatar_of_ || save_places_.empty())
		return std::nullopt;
	for (const GameServer &server : servers_->list()) {
		if (server.state == GameServer::Ready && server.index && server.index->saves)
			return SaveOwner{ server.url, save_places_, avatar_of_ };
	}
	return std::nullopt;
}

// Each time it opens, which is after each game, and when the profile or the server is another. What failed is tried again.
void Launcher::watch_saves(bool now)
{
	constexpr std::chrono::seconds FIRST(8), AGAIN(60), LATER(5 * 60);
	// They go before the games: they're small, and can't be had again.
	downloads_->hold(saves_->busy());
	if (console_mark_.empty())
		console_mark_ = console_mark();
	if (!interface_.settings().save_backup)
		return;
	const auto owner = save_owner();
	const SaveBackupStatus status = saves_->status();
	if (saves_->changes() != saves_changes_ || owner.has_value() != saves_taken_) {
		saves_changes_ = saves_->changes();
		saves_taken_ = owner.has_value();
		interface_.set_saves(saves_taken_, status);
		const bool failed = status.state == SaveBackupStatus::Failed;
		if (status.state == SaveBackupStatus::Copied && status.sent)
			event("Saves: " + std::to_string(status.sent) + " games copied to the server");
		else if (status.state == SaveBackupStatus::Restored)
			event("Saves: one was restored");
		else if (failed && status.problem != saves_problem_)
			event("Saves: it failed, problem " + std::to_string(status.problem));
		if (failed || status.state == SaveBackupStatus::Copied)
			saves_problem_ = status.problem;
	}
	if (!owner)
		return;
	if (*owner != saves_of_) {
		saves_of_ = *owner;
		saves_from_ = Clock::now() + FIRST;
	} else if (status.state == SaveBackupStatus::Failed && !saves_from_ && !saves_->busy()) {
		// What someone has to see to isn't worth asking often.
		const bool theirs = status.problem == SaveBackupStatus::Refused || status.problem == SaveBackupStatus::NoSpace;
		saves_from_ = Clock::now() + (theirs ? LATER : AGAIN);
	}
	if (now || (saves_from_ && Clock::now() >= *saves_from_)) {
		saves_from_.reset();
		downloads_->hold(true);
		saves_->back_up(*owner);
	}
}

// Some time after it opens, when the disk has less to do, and then seldom: it only changes along weeks.
void Launcher::watch_drive_health()
{
	constexpr std::chrono::seconds FIRST(20), AGAIN(30 * 60);
	const auto now = Clock::now();
	if (!health_asked_)
		health_asked_ = now - AGAIN + FIRST;
	if (now - *health_asked_ < AGAIN)
		return;
	health_asked_ = now;
	worker_->post([brought = brought_] {
		if (brought->closing)
			return;
		std::string why;
		if (const auto health = read_drive_health(&why))
			brought->drive_health.put(*health);
		else
			xsdk_log_write("hard drive: %s", why.c_str());
	});
}

// Once a second, as none of it changes faster.
void Launcher::refresh_status()
{
	set_time_zone();
	const time_t now = time(nullptr);
	tm local = {};
	char text[128];
	status_.now = now;
	if (localtime_r(&now, &local) && strftime(text, sizeof text, "%H:%M", &local))
		status_.clock = text;
	in_addr address = {};
	char ip[INET_ADDRSTRLEN];
	status_.ftp_address.clear();
	if (ftp_ && ftp_->listening() && xsdk_net_address(&address) == 0 && inet_ntop(AF_INET, &address, ip, sizeof ip))
		status_.ftp_address = ip;
	if (cover_loader_ && xsdk_net_address(&address) == 0)
		go_online();
	status_.ftp_user = account_.user;
	status_.ftp_password = account_.password;
	status_.bad_memory = bad_memory_;
	remote.assistants = interface_.settings().ftp && interface_.settings().assistants;
	if (remote.assistants) {
		const Heat heat = status_.heat.value_or(Heat{});
		char text[256];
		snprintf(text, sizeof text, R"({"version":"%s","clock":"%s","degrees":{"processor":%d,"graphics":%d,"memory":%d},"memory_mb":{"used":%u,"total":%u},"controllers":%u,"asks":true,"covers":)",
			XTREME360_VERSION, status_.clock.c_str(), static_cast<int>(heat.cpu), static_cast<int>(heat.gpu), static_cast<int>(heat.memory),
			static_cast<unsigned>(status_.memory_used >> 20), static_cast<unsigned>(status_.memory_total >> 20), static_cast<unsigned>(status_.pads.size()));
		std::vector<std::pair<std::string, CoversState>> covers;
		for (const std::string &address : interface_.settings().covers)
			covers.emplace_back(address, interface_.covers_state(address));
		const std::lock_guard lock(remote.status_mutex);
		remote.status = text + covers_json(covers) + "}";
	}
	status_.checking_memory = checker_ && checking_internal_;
	watch_drive_health();
	watch_saves();
	if (!reading_ && (scanned_.empty() || now % READINGS_SECONDS == 0)) {
		reading_ = true;
		worker_->post([brought = brought_, internal = internal_memory_, system = interface_.settings().system_partitions && mount_system_partition()] {
			if (!brought->closing)
				brought->readings.put(read_console(internal, system));
		});
	}
	// As soon as the tray moves, which the rest doesn't need.
	if (!std::exchange(reading_disc_, true)) {
		worker_->post([brought = brought_] {
			if (!brought->closing)
				brought->disc.put(read_disc());
		});
	}
	// Games that came over FTP, once it's quiet.
	int64_t uploaded = remote.last_upload;
	if (uploaded && now - uploaded > QUIET_SECONDS && remote.last_upload.compare_exchange_strong(uploaded, 0))
		scan();
	if (std::exchange(profile_changed_, false))
		refresh_profile();
}

// The name for the menu, and who to sign in next time.
void Launcher::refresh_profile()
{
	const auto profile = signed_in();
	status_.profile = profile ? profile->name : "";
	if (const uint64_t id = profile ? profile->id : 0; id != avatar_of_) {
		avatar_of_ = id;
		status_.avatar.reset();
	}
	// The same one may have changed clothes.
	avatar_wanted_ = profile.has_value();
	avatar_user_ = profile ? profile->user : 0;
	if (!profile) {
		brought_->achievements.put({});
		return;
	}
	worker_->post([brought = brought_, user = profile->user] {
		std::map<uint32_t, Achievements> achievements;
		for (const PlayedTitle &title : played_titles(user)) {
			achievements[title.id] = { title.unlocked, title.achievements };
		}
		brought->achievements.put(std::move(achievements));
	});
	char id[17];
	snprintf(id, sizeof id, "%016llX", static_cast<unsigned long long>(profile->id));
	if (id == profile_id_)
		return;
	profile_id_ = id;
	worker_->save_text(PROFILE_FILE, id);
}

// The console signs no one in for a launcher, so this does it: who was there last, or the only one there is.
void Launcher::sign_in_last()
{
	profile_id_ = load_kept(PROFILE_FILE, 64).text;
	if (signed_in())
		return;
	worker_->post([wanted = strtoull(profile_id_.c_str(), nullptr, 16)] {
		const std::vector<Profile> profiles = list_profiles();
		xsdk_log_write("profile: %u on the console", static_cast<unsigned>(profiles.size()));
		const auto same = std::find_if(profiles.begin(), profiles.end(), [&](const Profile &profile) { return profile.id == wanted; });
		if (same != profiles.end())
			(void)sign_in(same->id);
		else if (profiles.size() == 1)
			(void)sign_in(profiles[0].id);
	});
}

// Many games listen only to the first player, or to the one with the profile. So the controller in use becomes the first, and
// the profile goes to it.
void Launcher::follow_pad()
{
	if (!(pads_were_ & 1u << last_pad_))
		return;
	if (last_pad_ != 0 && put_pad_first(last_pad_)) {
		events().add("Controller " + std::to_string(last_pad_ + 1) + " is now the first");
		last_pad_ = 0;
		pads_were_ = 0; // all are named again
	}
	if (const auto profile = signed_in(); profile && profile->user != last_pad_)
		(void)sign_in(profile->id, last_pad_);
}

bool Launcher::run()
{
	if (!NT_SUCCESS(xsdk_present_open(XSDK_DISPLAY_1080P, 2, 1, &width_, &height_)))
		return false;
	// The GPU's clock before and after a frame, read once the frame is surely done.
	constexpr uint32_t CLOCKED = 4, WORDS = 2 * XSDK_GPU_CLOCK_WORDS;
	constexpr float GPU_CLOCKS_PER_MS = 498750.0f;
	volatile uint32_t *const clocks = xsdk_gpu_alloc(CLOCKED * WORDS * sizeof(uint32_t));
	if (!clocks)
		return false;
#ifdef XTREME360_DEV
	log("memory: screen open: " + describe_memory());
#endif
	set_time_zone();
	events().begin("Xtreme360 " XTREME360_VERSION ", kernel " + std::to_string(XboxKrnlVersion->build) + ", " + std::to_string(width_) + "x"
		+ std::to_string(height_) + ", in " + interface_.language());
	sign_in_last();
	start_resident();
	uint32_t frame = 0;
	FrameSteps steps;
	Clock::time_point last = Clock::now();
	// Ending with the Xbox menu open freezes the console.
	while (!remote.restart || menu_open_) {
		const uint16_t pressed = read_pads();
		steps.mark("pads");
		take_results();
		steps.mark("results");
		watch_update();
		watch_resident();
		steps.mark("resident");
		watch_plugins();
		watch_resident_plugins();
		steps.mark("plugins");
		watch_downloads(frame);
		steps.mark("downloads");
		if (frame % 60 == 0) {
			refresh_status();
			watch_events();
		}
		steps.mark("status");
		const Request request = interface_.update(pressed);
#ifdef XTREME360_DEV
		if (const auto wanted = remote.play.take()) {
			// "xex:" and the path of a program, which may be another copy of this one.
			if (wanted->starts_with("xex:")) {
				stop_threads();
				leave_residents();
				(void)launch_xex(wanted->substr(4));
				start_threads();
				continue;
			}
			const auto found = std::find_if(library_.games.begin(), library_.games.end(), [&](const Game &game) { return game.path.contains(*wanted); });
			// "net:" and part of a path, for one that's played from its server.
			for (size_t i = 0; wanted->starts_with("net:") && shelf_ && i < shelf_->games.size(); i++) {
				if (shelf_->streams(i) && shelf_->source(i).path.contains(wanted->substr(4)) && !std::exchange(preparing_network_, true))
					prepare_network(shelf_->url(i), shelf_->source(i));
			}
			if (found != library_.games.end()) {
				const Game game = *found;
				start(game);
				last = Clock::now();
				continue;
			}
			open_plugin(*wanted);
			last = Clock::now();
		}
#endif
		if (const auto wanted = remote.open.take()) {
			const auto found = std::find_if(library_.games.begin(), library_.games.end(), [&](const Game &game) { return game.path == *wanted; });
			if (found != library_.games.end() && (!interface_.settings().kids || found->kids) && !interface_.held_by_downloads(found->name)) {
				const Game game = *found;
				start(game);
				last = Clock::now();
				continue;
			}
		}
		answer(request);
		if (const auto ready = brought_->network.take()) {
			preparing_network_ = false;
			if (!ready->second) {
				start_network(ready->first);
				last = Clock::now();
				continue;
			}
			interface_.say(ready->second);
		}
		if (const auto wanted = remote.covers.take()) {
			const size_t space = std::min(wanted->find(' '), wanted->size());
			answer(interface_.add_covers(wanted->substr(0, space), wanted->substr(std::min(space + 1, wanted->size()))));
		}
		watch_assistant();
		steps.mark("update");
		if (request.play) {
			const Game game = *request.play;
			start(game);
			last = Clock::now();
			continue;
		}

		watch_menu(frame);
		steps.mark("menu");
		uint32_t address;
		// The Xbox menu can hold a frame up for seconds as it opens, and ending under it freezes the console, so this
		// waits for as long as it takes.
		for (uint32_t waited = STALL_MS; !NT_SUCCESS(xsdk_present_begin(&address, STALL_MS)); waited += STALL_MS)
			log_stall(frame, waited);
		steps.mark("wait");
		const Clock::time_point began = Clock::now();
		const float seconds = std::min(0.1f, std::chrono::duration<float>(began - last).count());
		last = began;
		volatile uint32_t *const words = clocks + frame % CLOCKED * WORDS;
		const float gpu_ms = frame < CLOCKED ? 0
			: static_cast<float>(xsdk_gpu_clock_value(words + XSDK_GPU_CLOCK_WORDS) - xsdk_gpu_clock_value(words)) / GPU_CLOCKS_PER_MS;
		xsdk_gpu_write_clock(xsdk_gpu_address(words), true);
		frame_ = frame;
		take_covers();
		steps.mark("cover");
		watch_avatar();
		steps.mark("avatar");
		ImGui_ImplXsdk_NewFrame(width_, height_);
		ImGui::NewFrame();
		interface_.draw(status_, static_cast<float>(width_), seconds);
		steps.mark("draw");
		(void)Canvas::warm_up(static_cast<float>(width_));
		steps.mark("letters");
		ImGui::Render();
		// Only color, which is all that fits at 1920x1080, and all that the screen needs.
		xsdk_gpu_set_resolve_clears(true, false);
		xsdk_gpu_set_target_at(width_, height_, 0, 0);
		ImGui_ImplXsdk_RenderDrawData(ImGui::GetDrawData());
		steps.mark("render");
		if (remote.photo.exchange(false))
			take_photo();
		xsdk_gpu_resolve(address, width_, height_, 0xFF000000);
		xsdk_gpu_write_clock(xsdk_gpu_address(words + XSDK_GPU_CLOCK_WORDS), true);
		const std::string report = times_.add(milliseconds_since(began), gpu_ms);
		xsdk_present_end();
		steps.mark("end");
		log(report);
		log(steps.finish(frame));
		if (remote.shot.exchange(false))
			save_shot(address);
		frame++;
	}
	stop_threads();
	leave_residents();
	events().end(updated_ ? "Restarting, as a new version is installed" : "Restarting the launcher");
	(void)launch_xex(updated_ ? PROGRAM_FILE : ExLoadedImageName);
	return false;
}

} // namespace x360
