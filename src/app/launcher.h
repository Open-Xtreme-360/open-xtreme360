// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "app/frame_times.h"
#include "app/readings.h"
#include "app/sound_player.h"
#include "core/cover.h"
#include "core/drive_health.h"
#include "core/event_log.h"
#include "core/files.h"
#include "core/library_worker.h"
#include "core/mailbox.h"
#include "core/navigation.h"
#include "core/saved_library.h"
#include "core/storage_check.h"
#include "pad/controllers_link.h"
#include "pad/link.h"
#include "services/downloads.h"
#include "services/ftp.h"
#include "services/game_servers.h"
#include "services/internet_clock.h"
#include "services/plugin_store.h"
#include "services/save_backup.h"
#include "services/updater.h"
#include "ui/interface.h"
#include "xsdk/avatar.h"
#include "xsdk/kernel.h"
#include "xsdk/system.h"
#include "xsdk/texture.h"

namespace x360 {

using Clock = std::chrono::steady_clock;

inline float milliseconds_since(Clock::time_point start)
{
	return std::chrono::duration<float, std::milli>(Clock::now() - start).count();
}

// In the launcher's own folder.
constexpr char OWN_FOLDER[] = "game:/";
constexpr char SETTINGS_FILE[] = "game:/settings.json";
constexpr char COVERS_FOLDER[] = "game:/covers";
constexpr char THEME_FILE[] = "game:/theme.json", THEMES_FOLDER[] = "game:/themes";
constexpr char PLAYED_FILE[] = "game:/playing.txt", PLAYED_NAME[] = "\\playing.txt";
constexpr char PLUGINS_NAME[] = "\\plugins\\";
constexpr char CONTROLLERS_PLUGIN[] = "controllers"; // whose driver's controllers the launcher maps
constexpr uint32_t CONTROLLERS = 4;
constexpr uint32_t BEGIN_TIMEOUT_MS = 5000;
constexpr uint32_t DISK_THREAD = 4, SPARE_THREAD = 5;

// What who reports a bug sends.
EventLog &events();

class Launcher {
public:
	Launcher();
	// Draws until there's a game to start or SITE RESTART. False if the screen failed.
	bool run();

private:
	Launcher(const KeptFile &theme, const KeptFile &settings);
	void start_covers();
	void start_threads();
	void stop_threads();
	void start_ftp();
	void start(const Game &game);
	void leave_for(const std::string &what, const std::function<std::string()> &launch);
	void open_plugin(const std::string &id, const std::string &file = "");
	void prepare_network(const std::string &server, const ServerGame &game);
	void start_network(const std::string &path);
	void watch_plugins();
	void watch_downloads(uint32_t frame);
	std::string plugin_data(const std::string &rom, const std::string &file = "") const;
	uint16_t read_pads();
	void change_game(const std::string &path, const std::function<void(Game &)> &change);
	void take_results();
	void measure_next();
	void watch_drive_health();
	std::optional<SaveOwner> save_owner() const;
	void watch_saves(bool now = false);
	void log(std::string text);
	void event(std::string what);
	void tell(const std::string &about, const std::string &what);
	void watch_events();
	void save_events(const std::string &drive);
	void log_stall(uint32_t frame, uint32_t waited_ms);
	void watch_menu(uint32_t frame);
	void refresh_status();
	void go_online();
	void set_time_zone();
	void refresh_profile();
	struct CloseAvatar {
		void operator()(XsdkAvatar *avatar) const;
	};
	struct FoundAvatar {
		std::string look, pixels; // what the console says of it, and its picture if that's known
		std::unique_ptr<XsdkAvatar, CloseAvatar> model; // to draw, if it isn't
	};
	struct DrawnAvatar {
		~DrawnAvatar() { xsdk_texture_free(&picture); }
		std::string look;
		std::unique_ptr<XsdkAvatar, CloseAvatar> model;
		XsdkTexture picture = {};
		uint32_t fence = 0;
	};
	void watch_avatar();
	static FoundAvatar find_avatar(uint32_t user);
	static std::shared_ptr<DrawnAvatar> draw_avatar(FoundAvatar found);
	static FoundAvatar keep_avatar(DrawnAvatar &drawn);
	void sign_in_last();
	void follow_pad();
	void name_pad(uint32_t user);
	int place_of(uint32_t user) const;
	void start_resident();
	void watch_resident();
	void watch_resident_plugins();
	static std::string resident_path(const Plugin &plugin);
	std::vector<Plugin> plugins_on() const;
	void leave_residents();
	void take_play_time(const std::string &kept);
	void answer(const Request &request);
	std::string answer_assistant(const std::string &command);
	void watch_assistant();
	void scan();
	void new_password();
	std::optional<ImTextureRef> art(const Game &game, Art kind);
	std::optional<ImTextureRef> blurred_art(const Game &game);
	struct CoverPicture;
	static void free_picture(CoverPicture &picture);
	void take_covers();
	void take_author();
	void take_free_games();
	void take_cover(const Cover &loaded);
	void watch_update();
	void forget_cover(const std::string &path);
	void save_settings();
	void recover(const KeptFile &file, const char *name, Rewrite rewrite);
	void look_after_kept_files();
	void save_shot(uint32_t address) const;
	void take_photo();

	SavedLibrary library_;
	Interface interface_;
	Navigation navigation_;
	Status status_;
	FtpAccount account_;
	std::optional<LibraryWorker> worker_;
	std::vector<std::pair<Game, bool>> to_measure_; // and whether with what it installed, the last one first
	std::shared_ptr<FtpServer> ftp_;
	std::optional<FileRunner> runner_;
	// What the disk's thread brings back. Its jobs hold on to it, as they may outlast a screen.
	struct Brought {
		Mailbox<Readings> readings;
		Mailbox<Disc> disc;
		Mailbox<DriveHealth> drive_health;
		Mailbox<Image> free_games; // the picture of their banner
		Mailbox<FoundAvatar> avatar;
		Mailbox<std::pair<std::string, std::vector<FileEntry>>> folders[2];
		Mailbox<std::pair<std::string, std::vector<Game>>> found;
		Mailbox<std::vector<std::string>> images;
		Mailbox<std::map<uint32_t, Achievements>> achievements; // of the profile signed in
		Mailbox<std::vector<ThemeFile>> themes;
		Mailbox<std::string> new_cover;
		Mailbox<std::pair<XtremepadLink *, std::string>> resident; // and the time it left in PLAYED_FILE
		Mailbox<std::string> plugins_stopped; // those the console stopped on, twice in a row
		Mailbox<std::vector<std::string>> residents_refused; // the plug-ins that didn't start, once all were tried
		Mailbox<bool> recovered; // something of the user's, from a copy or a snapshot
		Mailbox<std::pair<std::string, const char *>> network; // the path of what can be played from its server, or what to say
		Mailbox<bool> events_saved; // on the USB drive
		std::atomic<bool> closing = false;
	};
	std::shared_ptr<Brought> brought_ = std::make_shared<Brought>();
	std::optional<Clock::time_point> health_asked_;
	struct CoverPicture {
		XsdkTexture texture = {};
		XsdkTexture blur = {}; // goes along with it
		bool ready = false, has_blur = false;
		uint32_t used = 0; // the last frame that drew it
	};
	std::map<std::string, CoverPicture> art_[2]; // for each kind, by the game's path
	std::optional<CoverLoader> cover_loader_;
	std::optional<Updater> updater_;
	std::optional<PluginStore> store_;
	std::optional<GameServers> servers_;
	std::optional<Downloads> downloads_;
	std::optional<SaveBackup> saves_;
	std::string console_mark_;
	std::vector<SavePlace> save_places_;
	SaveBackupStatus::Problem saves_problem_ = SaveBackupStatus::None; // the last that was told
	SaveOwner saves_of_; // who was last copied
	std::optional<Clock::time_point> saves_from_; // when to copy next
	uint32_t saves_changes_ = 0;
	bool saves_taken_ = false;
	uint32_t server_changes_ = 0, downloads_arrived_ = 0;
	bool servers_asked_ = false, preparing_network_ = false;
	std::shared_ptr<const Shelf> shelf_; // whose covers are being looked for
	std::vector<Plugin> plugins_; // those installed
	uint32_t plugin_changes_ = 0;
	bool plugins_read_ = false, residents_checked_ = false;
	bool updating_alone_ = false, plugins_updated_ = false;
	std::optional<InternetClock> clock_;
	const std::string consoles_zone_ = getenv("TZ") ? getenv("TZ") : "UTC0";
	int zone_ = Settings::CONSOLES_ZONE;
	std::vector<std::string> plugins_were_on_; // when the games were last looked for
	bool looked_for_update_ = false;
	bool updated_ = false;
	std::string news_of_; // this version, until its news are shown
	bool noted_ = false;
	uint32_t frame_ = 0;
	bool reading_ = false, reading_disc_ = false;
	std::optional<SoundPlayer> sounds_;
	void start_sounds();
	int fan_now_ = 0; // as it was last told; 0 is the console's own control
	bool fan_rests_ = false; // it got too hot for the one chosen
	void watch_fan();
	std::vector<std::string> scanned_; // the drives with games, as they were when last looked through
	std::vector<uint16_t> presses_; // from a computer, to come one after the other
	std::optional<std::pair<Request, int>> leaving_; // what an assistant asked for that ends this, and the frames left
	std::string profile_id_;
	uint64_t avatar_of_ = 0;
	uint32_t avatar_user_ = 0;
	bool avatar_wanted_ = false, avatar_busy_ = false;
	std::shared_ptr<DrawnAvatar> drawn_avatar_; // until the GPU is done
	XsdkTexture avatar_picture_ = {}, author_picture_ = {}, free_games_picture_ = {};
	bool free_games_asked_ = false;
	XtremepadLink *resident_ = nullptr; // the plugin's memory, once it's loaded
	uint32_t pads_were_ = 0; // a bit for each player with a controller
	std::string pad_names_[CONTROLLERS];
	uint32_t last_pad_ = 0; // the player who pressed something last, whose controller shows first
	struct ResidentFile {
		std::string id, path, sha256;
		bool operator==(const ResidentFile &) const = default;
	};
	std::vector<ResidentFile> residents_; // those that are to stay loaded
	ControllersLink *controllers_ = nullptr; // one of them, in its own memory
	std::optional<Clock::time_point> residents_started_;
	std::optional<StorageChecker> checker_;
	Clock::time_point check_started_, job_started_;
	FrameTimes times_;
	std::map<std::string, std::string> told_; // the last event about each thing
	std::pair<std::string, int> driven_[CONTROLLER_PLACES]; // what the plug-in's driver says of each, and for how many seconds
	HANDLE system_events_ = XamNotifyCreateListener(1, 0);
	bool menu_open_ = false; // the Xbox menu, over the launcher
	bool profile_changed_ = true;
	uint32_t width_ = 0, height_ = 0;
	bool internal_memory_ = false;
	bool bad_memory_ = false;
	bool checking_internal_ = false;
};

} // namespace x360
