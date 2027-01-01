// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher on the console: input, the screens, the threads that do everything else, and starting games.
#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

#include "core/clock.h"
#include "core/cover.h"
#include "core/file.h"
#include "core/files.h"
#include "core/library_worker.h"
#include "core/mailbox.h"
#include "core/navigation.h"
#include "core/playtime.h"
#include "core/plugin.h"
#include "core/storage_check.h"
#include "imgui.h"
#include "imgui_impl_xsdk.h"
#include "pad/models.h"
#include "platform/xbox/avatar_shim.h"
#include "platform/xbox/console.h"
#include "platform/xbox/https.h"
#include "platform/xbox/resident.h"
#include "services/downloads.h"
#include "services/ftp.h"
#include "services/game_servers.h"
#include "services/plugin_store.h"
#include "services/internet_clock.h"
#include "services/updater.h"
#include "ui/assets.h"
#include "ui/interface.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/net.h"
#include "xsdk/present.h"
#include "xsdk/system.h"
#include "xsdk/texture.h"
#include "xsdk/thread.h"
#include "xsdk/avatar.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr char ACCOUNT_FILE[] = "game:/ftp.json";
constexpr char LIBRARY_FILE[] = "game:/library.json";
constexpr char SETTINGS_FILE[] = "game:/settings.json";
constexpr char COVERS_FOLDER[] = "game:/covers";
constexpr size_t COVERS_MAX = 64, WIDE_MAX = 4; // 8 and 3 MB of the console's 512
constexpr char THEME_FILE[] = "game:/theme.json";
constexpr char PROFILE_FILE[] = "game:/profile.txt";
constexpr char PLAYED_FILE[] = "game:/playing.txt", PLAYED_NAME[] = "\\playing.txt";
// There while the plug-ins that stay loaded start: their ids, a line each. If it's still there the next time, the console
// stopped in the middle.
constexpr char PLUGINS_MARK[] = "game:/plugins.starting";
constexpr int PLUGINS_SURE_SECONDS = 5;
constexpr char DOWNLOADS_FOLDER[] = "hdd:/Xtreme360/downloads"; // where the games go too, wherever this is
constexpr char PLUGINS_FOLDER[] = "game:/plugins", PLUGINS_NAME[] = "\\plugins\\";
constexpr char CONTROLLERS_PLUGIN[] = "controllers"; // whose driver's controllers the launcher maps
constexpr char CATALOG_URL[] = "https://raw.githubusercontent.com/Open-Xtreme-360/open-xtreme360/main/plugins/catalog.json";
constexpr char PROGRAM_FILE[] = "game:/default.xex", PREVIOUS_FILE[] = "game:/previous.xex";
constexpr char RELEASES_URL[] = "https://api.github.com/repos/Open-Xtreme-360/open-xtreme360/releases?per_page=10";
constexpr char SHOT_FILE[] = "game:/shot.tga";
constexpr char INTERNAL_FOLDER[] = "xtmu:/Xtreme360";
constexpr char INTERNAL_CHECK[] = "xtmu:/Xtreme360/check";
constexpr char HARD_DRIVE_CHECK[] = "hdd:/Xtreme360/check";
constexpr uint64_t CHECK_BYTES = 64 * 1024 * 1024;
constexpr uint32_t CONTROLLERS = 4;
constexpr uint32_t BEGIN_TIMEOUT_MS = 5000;
constexpr uint32_t STALL_MS = 500;
constexpr uint32_t FRAMES_A_REPORT = 600;
// The screen has processor 0; the others keep off its core.
constexpr uint32_t FTP_THREAD = 2;
constexpr uint32_t DISK_THREAD = 4;
constexpr uint32_t DOWNLOAD_THREAD = 3; // it checks all that comes
constexpr uint32_t AVATAR_SIZE = 128;
constexpr int READINGS_SECONDS = 2;
// How long after the last file sent over FTP to look for new games.
constexpr int64_t QUIET_SECONDS = 5;

// Set by the FTP server's SITE, which lets a new version be tried with no one at the console.
std::atomic<bool> restart = false;
std::atomic<bool> want_shot = false;
// An assistant's, by the MCP server on a computer, while Settings allow them.
std::atomic<bool> assistants_allowed = false;
std::atomic<bool> want_photo = false;
x360::Mailbox<std::string> remote_open; // a game's path
std::mutex condition_mutex;
std::string condition; // the console's, in JSON
std::atomic<int64_t> last_upload = 0; // seconds since 1970, 0 once its games were looked for
#ifdef XTREME360_DEV
x360::Mailbox<std::vector<uint16_t>> remote_presses;
x360::Mailbox<std::string> remote_play; // part of a game's path, or a plug-in's id
#endif
std::atomic<int> want_check = 0; // 1 for the internal memory, 2 for the hard drive

float milliseconds_since(Clock::time_point start)
{
	return std::chrono::duration<float, std::milli>(Clock::now() - start).count();
}

// What the CPU and the GPU spent on each frame since the last report, without the waits between frames.
struct FrameTimes {
	float cpu_total = 0, cpu_worst = 0, gpu_total = 0, gpu_worst = 0;
	uint32_t frames = 0, gpu_frames = 0, missed = 0;

	uint32_t reports = 0;

	// What to log once every FRAMES_A_REPORT, else empty: the first few, then only what went wrong.
	std::string add(float cpu_ms, float gpu_ms)
	{
		cpu_total += cpu_ms;
		cpu_worst = std::max(cpu_worst, cpu_ms);
		if (gpu_ms > 0) {
			gpu_total += gpu_ms;
			gpu_worst = std::max(gpu_worst, gpu_ms);
			gpu_frames++;
		}
		if (++frames < FRAMES_A_REPORT)
			return {};
		XsdkPresentStats shown;
		xsdk_present_stats(&shown);
		const uint32_t late = shown.missed - missed;
		const auto memory = read_memory();
		char text[160];
		snprintf(text, sizeof text, "frames: CPU %.2f ms (worst %.2f), GPU %.2f ms (worst %.2f), %u late in %u, %u MB in use",
			static_cast<double>(cpu_total / static_cast<float>(frames)), static_cast<double>(cpu_worst),
			static_cast<double>(gpu_total / static_cast<float>(std::max(gpu_frames, 1u))), static_cast<double>(gpu_worst),
			static_cast<unsigned>(late), static_cast<unsigned>(frames), static_cast<unsigned>(memory ? memory->used >> 20 : 0));
		const uint32_t count = reports + 1;
		*this = {};
		reports = count;
		missed = shown.missed;
#ifdef XTREME360_DEV
		return text;
#else
		return count <= 3 || late ? text : "";
#endif
	}
};

// What takes the disk's thread to find out.
struct Readings {
	std::vector<x360::Drive> drives;
	std::optional<x360::Heat> heat;
	std::optional<Memory> memory;
};

Readings read_console(bool internal_memory, bool system_partition)
{
	// Past this a USB drive is taken for a hard disk.
	constexpr uint64_t DISK_BYTES = 200'000'000'000;
	using x360::Drive;
	Readings readings;
	const auto add = [&](Drive::Kind kind, int number, const char *root, const char *device) {
		bool unreadable = false;
		const auto space = read_space(device, kind == Drive::Usb ? &unreadable : nullptr);
		if (unreadable)
			readings.drives.push_back({ kind, number, root, 0, 0, true });
		if (!space)
			return;
		if (kind == Drive::Usb && space->total >= DISK_BYTES)
			kind = Drive::External;
		readings.drives.push_back({ kind, number, root, space->total, space->free });
	};
	if (internal_memory)
		add(Drive::Internal, 0, "xtmu:/", "\\??\\xtmu:\\");
	add(Drive::HardDrive, 0, "hdd:/", "\\Device\\Harddisk0\\Partition1\\");
	add(Drive::Usb, 1, "usb0:/", "\\Device\\Mass0\\");
	add(Drive::Usb, 2, "usb1:/", "\\Device\\Mass1\\");
	add(Drive::Usb, 3, "usb2:/", "\\Device\\Mass2\\");
	if (system_partition)
		add(Drive::System, 0, "xtflash:/", "\\??\\xtflash:\\");
	if (const auto heat = read_temperatures())
		readings.heat = x360::Heat{ heat->cpu, heat->gpu, heat->memory };
	readings.memory = read_memory();
	return readings;
}

class Launcher {
public:
	Launcher();
	// Draws until there's a game to start or SITE RESTART. False if the screen failed.
	bool run();

private:
	void start_threads();
	void stop_threads();
	void start_ftp();
	void start(const x360::Game &game);
	void leave_for(const std::function<std::string()> &launch);
	void open_plugin(const std::string &id);
	void watch_plugins();
	void watch_downloads(uint32_t frame);
	std::string plugin_data(const std::string &rom) const;
	uint16_t read_pads();
	template <typename Change> void change_game(const std::string &path, Change change);
	void take_results();
	void measure_next();
	void log(std::string text);
	void log_stall(uint32_t frame, uint32_t waited_ms);
	void watch_menu(uint32_t frame);
	void refresh_status();
	void go_online();
	void set_time_zone();
	void refresh_profile();
	void sign_in_last();
	void name_pad(uint32_t user);
	int place_of(uint32_t user) const;
	void start_resident();
	void watch_resident();
	void watch_resident_plugins();
	// The plug-ins' own file, by which the console knows it.
	static std::string resident_path(const x360::Plugin &plugin);
	std::vector<x360::Plugin> plugins_on() const;
	void leave_residents();
	void take_play_time();
	void answer(const x360::Request &request);
	void scan();
	void new_password();
	std::optional<ImTextureRef> art(const x360::Game &game, x360::Art kind);
	void take_cover();
	void watch_update();
	void forget_cover(const std::string &path);
	void load_avatar();
	void take_avatar();
	void draw_avatar();
	void save_shot(uint32_t address) const;
	void save_photo(uint32_t address);

	x360::SavedLibrary library_;
	x360::Interface interface_;
	x360::Navigation navigation_;
	x360::Status status_;
	x360::FtpAccount account_;
	std::optional<x360::LibraryWorker> worker_;
	std::vector<std::string> to_measure_; // folders whose size isn't known yet
	std::shared_ptr<x360::FtpServer> ftp_;
	std::optional<x360::FileRunner> runner_;
	// What the disk's thread brings back. Its jobs hold on to it, as they may outlast a screen.
	struct Brought {
		x360::Mailbox<Readings> readings;
		x360::Mailbox<std::pair<std::string, std::vector<x360::FileEntry>>> folders[2];
		x360::Mailbox<std::pair<std::string, std::vector<x360::Game>>> found;
		x360::Mailbox<std::vector<std::string>> images;
		x360::Mailbox<std::string> new_cover;
		x360::Mailbox<XtremepadLink *> resident;
		x360::Mailbox<std::vector<std::string>> residents_refused; // the plug-ins that didn't start, once all were tried
		std::atomic<bool> closing = false;
	};
	std::shared_ptr<Brought> brought_ = std::make_shared<Brought>();
	struct CoverPicture {
		XsdkTexture texture = {};
		bool ready = false;
		uint32_t used = 0; // the last frame that drew it
	};
	std::map<std::string, CoverPicture> art_[2]; // for each kind, by the game's path
	std::optional<x360::CoverLoader> cover_loader_;
	std::optional<x360::Updater> updater_;
	std::optional<x360::PluginStore> store_;
	std::optional<x360::GameServers> servers_;
	std::optional<x360::Downloads> downloads_;
	uint32_t server_changes_ = 0, downloads_arrived_ = 0;
	bool servers_asked_ = false;
	std::vector<x360::Plugin> plugins_; // those installed
	uint32_t plugin_changes_ = 0;
	bool plugins_read_ = false, residents_checked_ = false;
	bool updating_alone_ = false, plugins_updated_ = false;
	std::optional<x360::InternetClock> clock_;
	const std::string consoles_zone_ = getenv("TZ") ? getenv("TZ") : "UTC0";
	int zone_ = x360::Settings::CONSOLES_ZONE;
	std::vector<std::string> plugins_were_on_; // when the games were last looked for
	bool looked_for_update_ = false;
	bool updated_ = false;
	uint32_t frame_ = 0;
	bool reading_ = false;
	std::vector<std::string> scanned_; // the drives with games, as they were when last looked through
#ifdef XTREME360_DEV
	std::vector<uint16_t> presses_;
#endif
	std::string profile_id_;
	XtremepadLink *resident_ = nullptr; // the plugin's memory, once it's loaded
	uint32_t pads_were_ = 0; // a bit for each player with a controller
	std::string pad_names_[CONTROLLERS];
	uint32_t last_pad_ = 0; // the player who pressed something last, whose controller shows first
	struct ResidentFile {
		std::string id, path, sha256;
		bool operator==(const ResidentFile &) const = default;
	};
	std::vector<ResidentFile> residents_; // those that are to stay loaded
	x360::ControllersLink *controllers_ = nullptr; // one of them, in its own memory
	std::optional<Clock::time_point> residents_started_;
	std::optional<x360::StorageChecker> checker_;
	Clock::time_point check_started_, job_started_;
	FrameTimes times_;
	HANDLE system_events_ = XamNotifyCreateListener(1, 0);
	bool menu_open_ = false; // the Xbox menu, over the launcher
	XsdkAvatar *avatar_ = nullptr;
	XsdkTexture avatar_picture_ = {};
	std::thread avatar_thread_;
	std::atomic<bool> avatar_loaded_ = false;
	XsdkAvatar *new_avatar_ = nullptr; // the loading thread's until avatar_loaded_
	bool avatar_wanted_ = true;
	bool profile_changed_ = true;
	uint32_t width_ = 0, height_ = 0;
	bool internal_memory_ = false;
	bool bad_memory_ = false;
	bool checking_internal_ = false;
};

std::vector<x360::LanguageFile> languages()
{
	return { { "en", x360::parse_language(x360::assets::lang_en()) }, { "pt-BR", x360::parse_language(x360::assets::lang_pt_br()) } };
}

Launcher::Launcher()
	: interface_(x360::parse_theme(x360::load_file(THEME_FILE, 64 * 1024)), languages(),
		  xsdk_system_language() == XSDK_LANGUAGE_PORTUGUESE ? "pt-BR" : "en", x360::parse_settings(x360::load_file(SETTINGS_FILE, 64 * 1024)))
{
	library_ = x360::parse_library(x360::load_file(LIBRARY_FILE, x360::LIBRARY_BYTES_MAX));
	interface_.set_library(library_.games);
	internal_memory_ = mount_internal_memory();
	bad_memory_ = internal_memory_ && x360::has_bad_storage(INTERNAL_CHECK);
	status_.version = XTREME360_VERSION;
	status_.art = [this](const x360::Game &game, x360::Art kind) { return art(game, kind); };
	if (const auto account = x360::parse_ftp_account(x360::load_file(ACCOUNT_FILE, 4096))) {
		account_ = *account;
	} else {
		new_password();
	}
	start_threads();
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
	(void)x360::save_file(ACCOUNT_FILE, x360::write_ftp_account(account_));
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
	std::vector<x360::RomSystem> systems;
	plugins_were_on_ = interface_.settings().plugins_on;
	for (const x360::Plugin &plugin : plugins_on())
		systems.insert(systems.end(), plugin.systems.begin(), plugin.systems.end());
	worker_->scan({ std::move(folders), std::move(packages), std::move(roms), std::move(systems) });
}

void Launcher::start_threads()
{
	brought_ = std::make_shared<Brought>();
	reading_ = false;
	scanned_.clear();
	cover_loader_.emplace(COVERS_FOLDER, [] { (void)xsdk_thread_move(DISK_THREAD); }, web_get, interface_.settings().covers);
	// Started from another file, such as the previous version, that one isn't what's replaced.
	const bool usual = std::string_view(ExLoadedImageName ? ExLoadedImageName : "").ends_with("\\default.xex");
	updater_.emplace(x360::UpdateSettings{ XTREME360_VERSION, RELEASES_URL, std::string(x360::assets::update_key()), PROGRAM_FILE,
		usual ? PREVIOUS_FILE : "", https_get, [] { (void)xsdk_thread_move(DISK_THREAD); } });
	store_.emplace(x360::PluginSettings{ PLUGINS_FOLDER, XTREME360_VERSION, CATALOG_URL, std::string(x360::assets::update_key()), https_get,
		[] { (void)xsdk_thread_move(DISK_THREAD); } });
	plugin_changes_ = 0;
	servers_.emplace(web_get, [] { (void)xsdk_thread_move(DISK_THREAD); });
	server_changes_ = downloads_arrived_ = 0;
	servers_asked_ = false;
	x360::DownloadSettings downloads;
	downloads.drive = "hdd:/";
	downloads.folder = DOWNLOADS_FOLDER;
	downloads.pull = open_pull();
	downloads.fetch = web_get;
	downloads.free_bytes = [](const std::string &) {
		const auto space = read_space("\\Device\\Harddisk0\\Partition1\\");
		return space ? space->free : 0;
	};
	downloads.on_thread = [] { (void)xsdk_thread_move(DOWNLOAD_THREAD); };
	downloads_.emplace(std::move(downloads));
	worker_.emplace(LIBRARY_FILE, [] { (void)xsdk_thread_move(DISK_THREAD); });
	start_ftp();
}

// Ends the last save too, so what's started next finds the console to itself.
void Launcher::stop_threads()
{
	brought_->closing = true;
	cover_loader_.reset();
	updater_.reset();
	store_.reset();
	servers_.reset();
	downloads_.reset();
	runner_.reset();
	worker_.reset();
	checker_.reset();
	ftp_.reset();
	if (avatar_thread_.joinable()) {
		avatar_loaded_ = false;
		take_avatar();
	}
}

void Launcher::start_ftp()
{
	if (account_.password.empty() || !interface_.settings().ftp)
		return;
	x360::FtpSettings settings;
	settings.account = account_;
	settings.drives = { { "Hdd1", "hdd:/" }, { "Usb0", "usb0:/" }, { "Usb1", "usb1:/" }, { "Usb2", "usb2:/" } };
	if (internal_memory_)
		settings.drives.push_back({ "OnBoardMU", "xtmu:/" });
	settings.on_thread = [] { (void)xsdk_thread_move(FTP_THREAD); };
	settings.address = [] {
		in_addr address = {};
		return xsdk_net_address(&address) == 0 ? address.s_addr : 0;
	};
	settings.on_transfer = [](const x360::FtpTransfer &transfer) {
		if (transfer.upload)
			last_upload = time(nullptr);
	};
	settings.site = [](std::string_view command) -> std::optional<std::string> {
		if (command == "RESTART") {
			restart = true;
		} else if (command == "STATUS" && assistants_allowed) {
			const std::lock_guard lock(condition_mutex);
			return condition;
		} else if (command == "PHOTO" && assistants_allowed) {
			want_photo = true;
		} else if (command.starts_with("OPEN ") && assistants_allowed) {
			remote_open.put(std::string(command.substr(5)));
		}
#ifdef XTREME360_DEV
		else if (command == "SHOT")
			want_shot = true;
		else if (command.starts_with("PRESS ")) {
			// Buttons in hexadecimal, one press after the other, to go through the screens from a computer.
			std::vector<uint16_t> presses;
			const std::string list(command.substr(6));
			for (char *at = const_cast<char *>(list.c_str()), *end = nullptr;; at = end) {
				const unsigned long press = strtoul(at, &end, 16);
				if (end == at)
					break;
				presses.push_back(static_cast<uint16_t>(press));
			}
			remote_presses.put(std::move(presses));
		}
		else if (command.starts_with("PLAY "))
			remote_play.put(std::string(command.substr(5)));
		else if (command == "CHECK" || command == "CHECK HDD")
			want_check = command == "CHECK" ? 1 : 2;
#endif
		else {
			return std::nullopt;
		}
		return "OK";
	};
	ftp_ = std::make_shared<x360::FtpServer>(std::move(settings));
}

void Launcher::name_pad(uint32_t user)
{
	const uint32_t model = identify_pad(user).value_or(0);
	pad_names_[user] = x360::pad_name(model);
	char text[96];
	snprintf(text, sizeof text, "controller %u: %08X, %s", static_cast<unsigned>(user + 1), static_cast<unsigned>(model), pad_names_[user].c_str());
	log(text);
}

// The controllers plug-in's for this player, or -1.
int Launcher::place_of(uint32_t user) const
{
	for (uint32_t i = 0; controllers_ && i < x360::CONTROLLER_PLACES; i++) {
		if (controllers_->pads[i].kind && controllers_->pads[i].user == user)
			return static_cast<int>(i);
	}
	return -1;
}

uint16_t Launcher::read_pads()
{
	x360::PadState pad;
	uint32_t here = 0;
	status_.pads.clear();
	const auto larger = [](int16_t a, int16_t b) { return std::abs(int{ a }) > std::abs(int{ b }) ? a : b; };
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		INPUT_STATE input = {};
		if (XamInputGetState(i, 0, &input) != ERROR_SUCCESS)
			continue;
		here |= 1u << i;
		const auto &now = input.gamepad;
		if (!(pads_were_ & 1u << i))
			name_pad(i);
		if (now.buttons)
			last_pad_ = i;
		status_.pads.insert(i == last_pad_ ? status_.pads.begin() : status_.pads.end(), { pad_names_[i], now.buttons, now.left_trigger, now.right_trigger, now.thumb_lx, now.thumb_ly, now.thumb_rx, now.thumb_ry, place_of(i) });
		pad.buttons |= now.buttons;
		pad.left_x = larger(now.thumb_lx, pad.left_x);
		pad.left_y = larger(now.thumb_ly, pad.left_y);
		pad.right_x = larger(now.thumb_rx, pad.right_x);
		pad.right_y = larger(now.thumb_ry, pad.right_y);
	}
	pads_were_ = here;
	uint16_t pressed = navigation_.update(pad, static_cast<uint32_t>(
		std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count()));
#ifdef XTREME360_DEV
	if (auto more = remote_presses.take())
		presses_.insert(presses_.end(), more->begin(), more->end());
	static uint32_t frame = 0;
	if (++frame % 12 == 0 && !presses_.empty()) {
		pressed |= presses_.front();
		presses_.erase(presses_.begin());
	}
#endif
	return pressed;
}

// Shows a change to one game at once and saves it.
template <typename Change> void Launcher::change_game(const std::string &path, Change change)
{
	const auto game = std::find_if(library_.games.begin(), library_.games.end(), [&](const x360::Game &g) { return g.path == path; });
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
}

// The Xbox menu, or a dialog of the console's, opening and closing, and profiles signing in and out.
void Launcher::watch_menu(uint32_t frame)
{
	constexpr uint32_t XN_SYS_UI = 9, XN_SYS_SIGNIN_CHANGED = 10;
	uint32_t id = 0, open = 0;
	while (system_events_ && XNotifyGetNext(system_events_, 0, &id, &open)) {
		if (id == XN_SYS_SIGNIN_CHANGED)
			avatar_wanted_ = profile_changed_ = true;
		if (id != XN_SYS_UI)
			continue;
		menu_open_ = open;
		log("menu: " + std::string(open ? "opened" : "closed") + " at frame " + std::to_string(frame));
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
	worker_->measure(std::move(to_measure_.back()));
	to_measure_.pop_back();
}

// What the other threads finished.
void Launcher::take_results()
{
	if (auto scanned = worker_->take_scan()) {
		library_ = x360::merge_library(std::move(*scanned), library_);
		interface_.set_library(library_.games);
		worker_->save(library_);
		to_measure_.clear();
		for (const x360::Game &game : library_.games) {
			if (!game.size_bytes)
				to_measure_.push_back(game.path);
		}
		if (!to_measure_.empty())
			measure_next();
		log("library: " + std::to_string(library_.games.size()) + " games");
	}
	if (const auto measured = worker_->take_measure()) {
		const auto game = std::find_if(library_.games.begin(), library_.games.end(), [&](const x360::Game &g) { return g.path == measured->first; });
		if (game != library_.games.end())
			game->size_bytes = measured->second;
		measure_next();
	}
	if (auto readings = brought_->readings.take()) {
		reading_ = false;
		interface_.set_drives(readings->drives);
		std::vector<std::string> roots;
		for (const x360::Drive &drive : readings->drives) {
			if (drive.kind != x360::Drive::Internal && drive.kind != x360::Drive::System && !drive.unreadable)
				roots.push_back(drive.root);
		}
		if (roots != scanned_) {
			scanned_ = std::move(roots);
			// Until the plug-ins are known, other consoles' games would look gone.
			if (plugin_changes_)
				scan();
		}
		status_.heat = readings->heat;
		if (readings->memory) {
			status_.memory_total = readings->memory->total;
			status_.memory_used = readings->memory->used;
		}
	}
	for (int side = 0; side < 2; side++) {
		if (auto folder = brought_->folders[side].take())
			interface_.set_folder(side, folder->first, std::move(folder->second));
	}
	if (auto found = brought_->found.take())
		interface_.set_found(found->first, std::move(found->second));
	if (const auto images = brought_->images.take())
		interface_.set_images(*images);
	if (const auto path = brought_->new_cover.take())
		forget_cover(*path);
	if (runner_) {
		const x360::FileProgress progress = runner_->progress();
		interface_.set_progress(progress);
		if (progress.finished) {
			log("files: " + progress.name + ": error " + std::to_string(static_cast<int>(progress.error)) + ", "
				+ std::to_string(progress.done >> 20) + " MB in " + std::to_string(static_cast<int>(milliseconds_since(job_started_))) + " ms");
			runner_.reset();
			scan();
		}
	}
	if (const int wanted = want_check.exchange(0); wanted && !checker_) {
		if (wanted == 1)
			(void)mkdir(INTERNAL_FOLDER, 0777);
		check_started_ = Clock::now();
		checking_internal_ = wanted == 1;
		checker_.emplace(wanted == 1 ? INTERNAL_CHECK : HARD_DRIVE_CHECK, CHECK_BYTES, [] { (void)xsdk_thread_move(DISK_THREAD); });
	}
	if (const auto check = checker_ ? checker_->result() : std::nullopt) {
		log("storage check: " + std::to_string(check->bytes >> 20) + " MB in " + std::to_string(static_cast<int>(milliseconds_since(check_started_)))
			+ " ms, " + std::to_string(check->bad_files) + " bad files" + (check->complete ? "" : ", cut short"));
		checker_.reset();
		if (checking_internal_ && (check->complete || check->bad_files))
			bad_memory_ = check->bad_files > 0;
	}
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
	assistants_allowed = interface_.settings().ftp && interface_.settings().assistants;
	if (assistants_allowed) {
		const x360::Heat heat = status_.heat.value_or(x360::Heat{});
		char text[256];
		snprintf(text, sizeof text, R"({"version":"%s","clock":"%s","degrees":{"processor":%d,"graphics":%d,"memory":%d},"memory_mb":{"used":%u,"total":%u},"controllers":%u})",
			XTREME360_VERSION, status_.clock.c_str(), static_cast<int>(heat.cpu), static_cast<int>(heat.gpu), static_cast<int>(heat.memory),
			static_cast<unsigned>(status_.memory_used >> 20), static_cast<unsigned>(status_.memory_total >> 20), static_cast<unsigned>(status_.pads.size()));
		const std::lock_guard lock(condition_mutex);
		condition = text;
	}
	status_.checking_memory = checker_ && checking_internal_;
	if (!reading_ && (scanned_.empty() || now % READINGS_SECONDS == 0)) {
		reading_ = true;
		worker_->post([brought = brought_, internal = internal_memory_, system = interface_.settings().system_partitions && mount_system_partition()] {
			if (!brought->closing)
				brought->readings.put(read_console(internal, system));
		});
	}
	// Games that came over FTP, once it's quiet.
	int64_t uploaded = last_upload;
	if (uploaded && now - uploaded > QUIET_SECONDS && last_upload.compare_exchange_strong(uploaded, 0))
		scan();
	if (std::exchange(profile_changed_, false))
		refresh_profile();
}

// Once a second while there's a network. The date first, as a secure connection fails with a wrong one.
void Launcher::go_online()
{
	const x360::Settings &settings = interface_.settings();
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
	setenv("TZ", (zone == x360::Settings::CONSOLES_ZONE ? consoles_zone_ : x360::time_zone_posix(zone)).c_str(), 1);
	tzset();
}

// The name for the menu, and who to sign in next time.
void Launcher::refresh_profile()
{
	const auto profile = signed_in();
	status_.profile = profile ? profile->name : "";
	if (!profile)
		return;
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
	profile_id_ = x360::load_file(PROFILE_FILE, 64);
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

// Loads the plugin that counts play time.
void Launcher::start_resident()
{
	worker_->post([brought = brought_] {
		if (!brought->closing)
			brought->resident.put(load_resident());
	});
}

void Launcher::watch_resident()
{
	if (const auto loaded = brought_->resident.take()) {
		resident_ = *loaded;
		take_play_time();
	}
}

std::vector<x360::Plugin> Launcher::plugins_on() const
{
	const std::vector<std::string> &on = interface_.settings().plugins_on;
	std::vector<x360::Plugin> found;
	std::copy_if(plugins_.begin(), plugins_.end(), std::back_inserter(found),
		[&](const x360::Plugin &plugin) { return std::find(on.begin(), on.end(), plugin.id) != on.end(); });
	return found;
}

std::string Launcher::resident_path(const x360::Plugin &plugin) { return own_folder() + PLUGINS_NAME + plugin.id + "\\" + plugin.resident; }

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
		residents_checked_ = true;
		const std::string stopped = x360::load_file(PLUGINS_MARK, 1024);
		(void)remove(PLUGINS_MARK);
		for (const x360::Plugin &plugin : plugins_) {
			// One loaded before this title that's off now has to leave.
			if (!plugin.resident.empty())
				residents_.push_back({ plugin.id, resident_path(plugin), "" });
			if (!stopped.contains(plugin.id + "\n"))
				continue;
			interface_.turn_off_plugin(plugin.id);
			interface_.say("plugin_stopped_console", { plugin.name(interface_.language()) });
			worker_->save_text(SETTINGS_FILE, x360::write_settings(interface_.settings()));
		}
	}
	if (const auto refused = brought_->residents_refused.take()) {
		residents_started_ = Clock::now();
		const auto controllers = std::find_if(residents_.begin(), residents_.end(), [](const ResidentFile &file) { return file.id == CONTROLLERS_PLUGIN; });
		controllers_ = controllers == residents_.end() ? nullptr : find_controllers(controllers->path);
		interface_.set_controllers(controllers_);
		for (const x360::Plugin &plugin : plugins_) {
			if (std::find(refused->begin(), refused->end(), plugin.id) != refused->end())
				interface_.say("plugin_not_started", { plugin.name(interface_.language()) });
		}
	}
	if (residents_started_ && Clock::now() - *residents_started_ > std::chrono::seconds(PLUGINS_SURE_SECONDS)) {
		residents_started_.reset();
		worker_->post([] { (void)remove(PLUGINS_MARK); });
	}
	std::vector<ResidentFile> wanted;
	for (const x360::Plugin &plugin : plugins_on()) {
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
			if (!stays || (!file.sha256.empty() && !in(wanted, file)))
				(void)stop_resident_plugin(file.path);
		}
		std::string ids;
		for (const ResidentFile &file : wanted)
			ids += in(before, file) ? "" : file.id + "\n";
		if (brought->closing)
			return;
		if (ids.empty() || !x360::save_file(PLUGINS_MARK, ids))
			return brought->residents_refused.put({});
		std::vector<std::string> refused;
		for (const ResidentFile &file : wanted) {
			if (in(before, file))
				continue;
			const std::string local = std::string(PLUGINS_FOLDER) + "/" + file.id + "/" + file.path.substr(file.path.find_last_of('\\') + 1);
			if (x360::sha256(x360::load_file(local, 32 * 1024 * 1024)) != file.sha256 || !load_resident_plugin(file.path))
				refused.push_back(file.id);
		}
		brought->residents_refused.put(std::move(refused));
	});
}

// What was played since the launcher last ran: from the plugin, or from the file it keeps if the console was turned off.
void Launcher::take_play_time()
{
	std::optional<x360::Played> played;
	if (resident_ && resident_->play_state != XTREMEPAD_IDLE) {
		played = { resident_->game, resident_->play_seconds };
		resident_->play_state = XTREMEPAD_IDLE;
	} else {
		played = x360::parse_played(x360::load_file(PLAYED_FILE, 1024));
	}
	worker_->post([] { (void)remove(PLAYED_FILE); });
	if (!played)
		return;
	log("played: " + played->path + ": " + std::to_string(played->seconds) + " s");
	if (const uint32_t minutes = x360::minutes_played(played->seconds))
		change_game(played->path, [minutes](x360::Game &game) { game.play_minutes += minutes; });
}

// Does what the screens ask for, except starting a game.
void Launcher::answer(const x360::Request &request)
{
	if (request.save_settings) {
		worker_->save_text(SETTINGS_FILE, x360::write_settings(interface_.settings()));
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
		worker_->save_text(THEME_FILE, x360::write_theme(interface_.theme()));
	if (!request.favorite.empty())
		change_game(request.favorite, [](x360::Game &game) { game.favorite = !game.favorite; });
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
		worker_->save_text(SETTINGS_FILE, x360::write_settings(interface_.settings()));
		store_->remove(request.remove_plugin);
	}
	if (!request.open_plugin.empty())
		open_plugin(request.open_plugin);
	if (request.look_at_servers)
		servers_->look(interface_.settings().servers);
	if (request.save_profiles && controllers_)
		worker_->save_text(std::string(PLUGINS_FOLDER) + "/" + CONTROLLERS_PLUGIN + "/user-profiles.bin", x360::profiles_file(*controllers_));
	if (request.look_for_covers) {
		cover_loader_->look_in(interface_.settings().covers);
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
		want_check = 1;
	if (request.sign_in)
		(void)XamShowSigninUI(1, 0);
	for (const auto &[side, folder] : request.list) {
		worker_->post([brought = brought_, side, folder] {
			if (!brought->closing)
				brought->folders[side].put({ folder, x360::list_entries(folder) });
		});
	}
	if (!request.find.empty()) {
		worker_->post([brought = brought_, drive = request.find] {
			std::vector<x360::Game> games = x360::find_games(drive, &brought->closing);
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
		worker_->post([brought = brought_, folders = std::move(folders)] { brought->images.put(x360::list_images(folders)); });
	}
	if (request.cover) {
		const auto game = std::find_if(library_.games.begin(), library_.games.end(), [&](const auto &one) { return one.path == request.cover->first; });
		if (game != library_.games.end()) {
			worker_->post([brought = brought_, game = x360::Game(*game), image = request.cover->second] {
				(void)mkdir(COVERS_FOLDER, 0777);
				if (!x360::set_cover(COVERS_FOLDER, game, image))
					xsdk_log_write("cover: %s can't be used", image.c_str());
				brought->new_cover.put(game.path);
			});
		}
	}
	if (request.cancel_job && runner_)
		runner_->cancel();
	if (request.power != x360::Power::None) {
		stop_threads();
		leave_residents();
		if (request.power == x360::Power::OriginalMenu)
			(void)launch_original_menu();
		else
			leave_to_firmware(request.power == x360::Power::Restart ? Firmware::Restart : Firmware::PowerOff);
		// It didn't work.
		start_threads();
	}
}

void Launcher::watch_update()
{
	const x360::UpdateStatus update = updater_->status();
	const bool was_ready = interface_.update_ready();
	interface_.set_update(update);
	if (!was_ready && interface_.update_ready()) {
		if (interface_.settings().auto_update && !std::exchange(updating_alone_, true))
			updater_->install();
		else
			interface_.say("update_found", { update.version });
	}
	if (update.state != x360::UpdateStatus::Installed || std::exchange(updated_, true))
		return;
	// No one asked for it now, so what they're doing goes on.
	if (updating_alone_)
		interface_.say("update_next_time", { update.version });
	else
		restart = true;
}

void Launcher::watch_plugins()
{
	interface_.set_plugin_status(store_->status());
	const uint32_t changes = store_->changes();
	if (changes == plugin_changes_)
		return;
	plugin_changes_ = changes;
	plugins_ = store_->installed();
	plugins_read_ = true;
	interface_.set_plugins(plugins_, store_->available());
	if (interface_.settings().auto_update && store_->status().looked && !std::exchange(plugins_updated_, true)) {
		for (const std::string &id : interface_.plugins_to_update())
			store_->install(id);
	}
	if (!scanned_.empty())
		scan();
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
		interface_.set_servers(servers_->list());
	}
	interface_.set_downloads(downloads_->list());
	const uint32_t arrived = downloads_->arrived();
	if (arrived != downloads_arrived_) {
		downloads_arrived_ = arrived;
		scan();
	}
}

// What a plug-in's program gets as its launch data: a line for each thing, as docs/plugins.md says.
std::string Launcher::plugin_data(const std::string &rom) const
{
	char accent[8];
	snprintf(accent, sizeof accent, "%06X", static_cast<unsigned>(interface_.theme().accent & 0xFFFFFF));
	return "xtreme360=1\nback=" + std::string(ExLoadedImageName ? ExLoadedImageName : "") + "\nlanguage=" + interface_.language()
		+ "\naccent=" + accent + (rom.empty() ? "" : "\nrom=" + rom) + "\n";
}

void Launcher::open_plugin(const std::string &id)
{
	const std::vector<x360::Plugin> on = plugins_on();
	const auto plugin = std::find_if(on.begin(), on.end(), [&](const x360::Plugin &one) { return one.id == id; });
	if (plugin == on.end() || plugin->program.empty())
		return;
	leave_for([path = own_folder() + PLUGINS_NAME + id + "\\" + plugin->program, data = plugin_data("")] { return launch_plugin(path, data); });
}

// Asks for it the first time, so it shows some frames later.
std::optional<ImTextureRef> Launcher::art(const x360::Game &game, x360::Art kind)
{
	const auto [at, is_new] = art_[static_cast<int>(kind)].try_emplace(game.path);
	if (is_new && cover_loader_)
		cover_loader_->want(game, kind);
	CoverPicture &picture = at->second;
	picture.used = frame_;
	return picture.ready ? std::optional(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&picture.texture)))) : std::nullopt;
}

// One a frame at most, which takes the place of the one drawn longest ago.
void Launcher::take_cover()
{
	// Past this many frames the GPU is done with a picture.
	constexpr uint32_t IDLE_FRAMES = 4;
	const auto loaded = cover_loader_ ? cover_loader_->take() : std::nullopt;
	if (!loaded)
		return;
	const bool wide = loaded->art == x360::Art::Wide;
	log((wide ? "wide picture: " : "cover: ") + loaded->path + (loaded->levels.empty() ? ": none, " : ": ") + std::to_string(loaded->milliseconds) + " ms");
	std::map<std::string, CoverPicture> &pictures = art_[wide];
	const auto at = pictures.find(loaded->path);
	if (at == pictures.end() || at->second.ready || loaded->levels.empty())
		return;
	if (static_cast<size_t>(std::count_if(pictures.begin(), pictures.end(), [](const auto &one) { return one.second.ready; })) >= (wide ? WIDE_MAX : COVERS_MAX)) {
		auto oldest = pictures.end();
		for (auto one = pictures.begin(); one != pictures.end(); ++one) {
			if (one->second.ready && one->second.used + IDLE_FRAMES < frame_ && (oldest == pictures.end() || one->second.used < oldest->second.used))
				oldest = one;
		}
		if (oldest == pictures.end())
			return;
		xsdk_texture_free(&oldest->second.texture);
		pictures.erase(oldest);
	}
	const x360::ArtSize size = x360::size_of(loaded->art);
	const uint32_t width = static_cast<uint32_t>(size.width), levels = static_cast<uint32_t>(size.levels);
	XsdkTexture &texture = at->second.texture;
	if (!NT_SUCCESS(xsdk_texture_create(&texture, XSDK_FORMAT_DXT1, width, static_cast<uint32_t>(size.height), levels, true)))
		return;
	for (uint32_t level = 0; level < levels; level++)
		xsdk_texture_upload(&texture, level, loaded->levels[level].data(), (width >> level) / 4 * 8);
	at->second.ready = true;
}

void Launcher::forget_cover(const std::string &path)
{
	for (auto &pictures : art_) {
		const auto at = pictures.find(path);
		if (at == pictures.end())
			continue;
		if (at->second.ready) {
			(void)xsdk_gpu_wait(xsdk_gpu_fence(), BEGIN_TIMEOUT_MS);
			xsdk_texture_free(&at->second.texture);
		}
		pictures.erase(at);
	}
}

// On a thread of its own, as it reads the console's files for a quarter of a second.
void Launcher::load_avatar()
{
	(void)xsdk_thread_move(DISK_THREAD);
	const Clock::time_point began = Clock::now();
	int result = XSDK_AVATAR_ERROR_NOT_FOUND;
	for (uint32_t user = 0; user < CONTROLLERS && result != XSDK_AVATAR_OK; user++)
		result = xsdk_avatar_load_profile(&new_avatar_, user);
	xsdk_log_write("avatar: result %d in %.0f ms", result, static_cast<double>(milliseconds_since(began)));
	if (result != XSDK_AVATAR_OK)
		new_avatar_ = nullptr;
	avatar_loaded_ = true;
}

// Back on the thread that draws.
void Launcher::take_avatar()
{
	avatar_thread_.join();
	xtreme360_avatar_load_end();
	if (avatar_) {
		// The last frames may still be drawing it.
		(void)xsdk_gpu_wait(xsdk_gpu_fence(), BEGIN_TIMEOUT_MS);
		xsdk_avatar_close(avatar_);
	}
	avatar_ = std::exchange(new_avatar_, nullptr);
	status_.has_avatar = false;
	if (!avatar_)
		return;
	if (!avatar_picture_.address
		&& !NT_SUCCESS(xsdk_texture_create(&avatar_picture_, XSDK_FORMAT_A8R8G8B8, AVATAR_SIZE, AVATAR_SIZE, 1, true))) {
		avatar_picture_ = {};
		xsdk_avatar_close(std::exchange(avatar_, nullptr));
		return;
	}
	(void)xsdk_avatar_play(avatar_, XSDK_AVATAR_ANIMATION_WAVE, XSDK_AVATAR_ONCE);
	(void)xsdk_avatar_queue(avatar_, XSDK_AVATAR_ANIMATION_STAND, XSDK_AVATAR_LOOP);
	status_.avatar = ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&avatar_picture_)));
	status_.has_avatar = true;
}

// Head and shoulders, into a picture of their own, as at 1920x1080 the screen leaves eDRAM no room for depth.
void Launcher::draw_avatar()
{
	// The first copy is only for the clear after it: the screen's color was where the depth goes.
	xsdk_gpu_set_resolve_clears(true, true);
	xsdk_gpu_set_target(AVATAR_SIZE, AVATAR_SIZE);
	xsdk_gpu_resolve_texture(&avatar_picture_, 0);
	xsdk_gpu_set_target(AVATAR_SIZE, AVATAR_SIZE);
	const float eye[3] = { 0.0f, 1.3f, 2.6f }, target[3] = { 0.0f, 1.24f, 0.0f };
	float view_projection[16];
	xsdk_avatar_camera(view_projection, eye, target, 0.27f, 1.0f, 0.1f, 30.0f);
	XsdkDepthStencil setting = {};
	setting.depth_test = setting.depth_write = true;
	setting.depth_compare = XSDK_COMPARE_LESS_EQUAL;
	XsdkDepthStencilState depth;
	xsdk_gpu_depth_stencil_state(&depth, &setting);
	xsdk_gpu_set_depth_stencil(&depth);
	xsdk_avatar_update(avatar_, 1.0f / 60.0f);
	xsdk_avatar_draw(avatar_, view_projection);
	xsdk_gpu_resolve_texture(&avatar_picture_, 0);
}

// The frame that was just queued, as a .tga, to check the drawing from a PC.
void Launcher::save_shot(uint32_t address) const
{
	XsdkTexture frame;
	if (!NT_SUCCESS(xsdk_gpu_wait(xsdk_gpu_fence(), BEGIN_TIMEOUT_MS))
		|| !NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, width_, height_, 1, true)))
		return;
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	constexpr uint32_t ROWS_AT_ONCE = 32;
	std::vector<uint8_t> rows(size_t{ width_ } * 4 * ROWS_AT_ONCE);
	const uint8_t header[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<uint8_t>(width_), static_cast<uint8_t>(width_ >> 8),
		static_cast<uint8_t>(height_), static_cast<uint8_t>(height_ >> 8), 32, 0x28 };
	FILE *const file = fopen(SHOT_FILE, "wb");
	if (!file)
		return;
	fwrite(header, 1, sizeof header, file);
	for (uint32_t y = 0; y < height_; y += ROWS_AT_ONCE) {
		const uint32_t count = std::min(ROWS_AT_ONCE, height_ - y);
		xsdk_texture_download_rows(&frame, 0, y, count, rows.data(), width_ * 4);
		fwrite(rows.data(), 1, size_t{ width_ } * 4 * count, file);
	}
	fclose(file);
}

// The same for an assistant, at half the size, which is quick to send. Only reading it holds the screen up.
void Launcher::save_photo(uint32_t address)
{
	XsdkTexture frame;
	if (!NT_SUCCESS(xsdk_gpu_wait(xsdk_gpu_fence(), BEGIN_TIMEOUT_MS))
		|| !NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, width_, height_, 1, true)))
		return;
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	const uint32_t width = width_ / 2, height = height_ / 2, pitch = width_ * 4;
	const char header[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<char>(width), static_cast<char>(width >> 8), static_cast<char>(height),
		static_cast<char>(height >> 8), 24, 0x20 };
	std::string photo(header, sizeof header);
	photo.reserve(sizeof header + size_t{ width } * height * 3);
	std::vector<uint8_t> rows(size_t{ pitch } * 2);
	for (uint32_t y = 0; y < height; y++) {
		xsdk_texture_download_rows(&frame, 0, y * 2, 2, rows.data(), pitch);
		for (uint32_t x = 0; x < width; x++) {
			for (uint32_t color = 0; color < 3; color++) {
				const uint8_t *const at = rows.data() + size_t{ x } * 8 + color;
				photo += static_cast<char>((at[0] + at[4] + at[pitch] + at[pitch + 4] + 2) / 4);
			}
		}
	}
	worker_->save_text(SHOT_FILE, std::move(photo));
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

void Launcher::start(const x360::Game &game)
{
	std::function<std::string()> launch = [&game] { return game.kind == x360::GameKind::Folder ? launch_xex(game.path) : launch_package(game.path); };
	if (game.kind == x360::GameKind::Rom) {
		std::string program;
		for (const x360::Plugin &plugin : plugins_on()) {
			for (const x360::RomSystem &system : plugin.systems) {
				if (system.name == game.system)
					program = own_folder() + PLUGINS_NAME + plugin.id + "\\" + system.program;
			}
		}
		if (program.empty())
			return interface_.say("plugin_needed");
		launch = [program, data = plugin_data(game.path)] { return launch_plugin(program, data); };
	}
	change_game(game.path, [](x360::Game &played) { played.last_played = time(nullptr); });
	if (resident_ && game.path.size() < sizeof resident_->game) {
		const std::string file = own_folder() + PLAYED_NAME;
		snprintf(resident_->play_file, sizeof resident_->play_file, "%s", file.c_str());
		snprintf(resident_->game, sizeof resident_->game, "%s", game.path.c_str());
		resident_->play_seconds = 0;
		resident_->play_state = XTREMEPAD_ARMED;
	}
	leave_for(launch);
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
	sign_in_last();
	start_resident();
	uint32_t frame = 0;
	Clock::time_point last = Clock::now();
	// Ending with the Xbox menu open freezes the console.
	while (!restart || menu_open_) {
		const uint16_t pressed = read_pads();
		take_results();
		watch_update();
		watch_resident();
		watch_plugins();
		watch_resident_plugins();
		watch_downloads(frame);
		if (frame % 60 == 0)
			refresh_status();
		const x360::Request request = interface_.update(pressed);
#ifdef XTREME360_DEV
		if (const auto wanted = remote_play.take()) {
			const auto found = std::find_if(library_.games.begin(), library_.games.end(), [&](const x360::Game &game) { return game.path.contains(*wanted); });
			if (found != library_.games.end()) {
				const x360::Game game = *found;
				start(game);
				last = Clock::now();
				continue;
			}
			open_plugin(*wanted);
			last = Clock::now();
		}
#endif
		if (const auto wanted = remote_open.take()) {
			const auto found = std::find_if(library_.games.begin(), library_.games.end(), [&](const x360::Game &game) { return game.path == *wanted; });
			if (found != library_.games.end()) {
				const x360::Game game = *found;
				start(game);
				last = Clock::now();
				continue;
			}
		}
		answer(request);
		if (request.play) {
			const x360::Game game = *request.play;
			start(game);
			last = Clock::now();
			continue;
		}

		watch_menu(frame);
		uint32_t address;
		// The Xbox menu can hold a frame up for seconds as it opens, and ending under it freezes the console, so this
		// waits for as long as it takes.
		for (uint32_t waited = STALL_MS; !NT_SUCCESS(xsdk_present_begin(&address, STALL_MS)); waited += STALL_MS)
			log_stall(frame, waited);
		const Clock::time_point began = Clock::now();
		const float seconds = std::min(0.1f, std::chrono::duration<float>(began - last).count());
		last = began;
		volatile uint32_t *const words = clocks + frame % CLOCKED * WORDS;
		const float gpu_ms = frame < CLOCKED ? 0
			: static_cast<float>(xsdk_gpu_clock_value(words + XSDK_GPU_CLOCK_WORDS) - xsdk_gpu_clock_value(words)) / GPU_CLOCKS_PER_MS;
		xsdk_gpu_write_clock(xsdk_gpu_address(words), true);
		if (avatar_wanted_ && !avatar_thread_.joinable()) {
			avatar_wanted_ = false;
			xtreme360_avatar_load_begin();
			avatar_thread_ = std::thread([this] { load_avatar(); });
		}
		if (avatar_loaded_.exchange(false))
			take_avatar();
		frame_ = frame;
		take_cover();
		if (status_.has_avatar)
			draw_avatar();
		ImGui_ImplXsdk_NewFrame(width_, height_);
		ImGui::NewFrame();
		interface_.draw(status_, static_cast<float>(width_), seconds);
		(void)x360::Canvas::warm_up(static_cast<float>(width_));
		ImGui::Render();
		// Only color, which is all that fits at 1920x1080, and all that the screen needs.
		xsdk_gpu_set_resolve_clears(true, false);
		xsdk_gpu_set_target_at(width_, height_, 0, 0);
		ImGui_ImplXsdk_RenderDrawData(ImGui::GetDrawData());
		xsdk_gpu_resolve(address, width_, height_, 0xFF000000);
		xsdk_gpu_write_clock(xsdk_gpu_address(words + XSDK_GPU_CLOCK_WORDS), true);
		const std::string report = times_.add(milliseconds_since(began), gpu_ms);
		xsdk_present_end();
		log(report);
		if (want_shot.exchange(false))
			save_shot(address);
		if (want_photo.exchange(false))
			save_photo(address);
		frame++;
	}
	stop_threads();
	leave_residents();
	(void)launch_xex(updated_ ? PROGRAM_FILE : ExLoadedImageName);
	return false;
}

} // namespace

int main()
{
	const Clock::time_point opened = Clock::now();
	if (!NT_SUCCESS(xsdk_gpu_open())) {
		xsdk_log_write("start: opening the GPU failed");
		return 1;
	}
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	xsdk_gpu_set_depth_clear(1.0f, 0);
	if (!ImGui_ImplXsdk_Init())
		return 1;
	x360::Canvas::load_fonts();
	Launcher launcher;
	xsdk_log_write("start: time zone %s", getenv("TZ") ? getenv("TZ") : "not set");
	xsdk_log_write("start: ready to draw after %.0f ms", static_cast<double>(milliseconds_since(opened)));
	return launcher.run() ? 0 : 1;
}
