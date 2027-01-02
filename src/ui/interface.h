// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/cover_address.h"
#include "core/cover.h"
#include "core/drive_health.h"
#include "core/files.h"
#include "core/language.h"
#include "core/library.h"
#include "core/qr_code.h"
#include "core/search.h"
#include "core/settings.h"
#include "core/sounds.h"
#include "core/speed_history.h"
#include "core/theme.h"
#include "services/downloads.h"
#include "pad/mapping.h"
#include "services/game_servers.h"
#include "services/plugin_store.h"
#include "services/save_backup.h"
#include "services/updater.h"
#include "ui/elastic.h"
#include "ui/lift.h"
#include "ui/canvas.h"
#include "ui/keyboard.h"
#include "ui/layout.h"

namespace x360 {

struct Drive {
	enum Kind { Internal, HardDrive, External, Usb, System };
	Kind kind = HardDrive;
	int number = 0;   // of a USB drive, from 1
	std::string root; // such as "usb0:/"
	uint64_t total_bytes = 0, free_bytes = 0;
	bool unreadable = false; // it's there, in a format the console doesn't read
};

struct Achievements {
	uint32_t unlocked = 0, total = 0;
};

struct Pad {
	std::string name;
	uint16_t buttons = 0;
	uint8_t left_trigger = 0, right_trigger = 0;
	int16_t left_x = 0, left_y = 0, right_x = 0, right_y = 0;
	int place = -1; // in the controllers plug-in's driver, if it drives it
	bool guide = false;
};

struct Heat {
	float cpu = 0, gpu = 0, memory = 0; // Celsius
};

enum class DiscDrive { Empty, Disc, Open };

// What the screens show that comes from the console.
struct Status {
	std::string clock;
	int64_t now = 0; // seconds since 1970, to tell today from yesterday
	std::string profile; // empty if no one is signed in
	std::optional<ImTextureRef> avatar; // the profile's, square, on a transparent background
	std::optional<ImTextureRef> author; // the picture of who makes it, square
	std::optional<ImTextureRef> free_games; // scenes of them, with room for words on the left
	float holding_b = 0; // how far it's from closing, up to 1
	std::optional<DiscDrive> disc; // nothing until it's known
	std::vector<Pad> pads; // those that are connected
	std::optional<Heat> heat;
	uint64_t memory_total = 0, memory_used = 0;
	bool bad_memory = false;      // the internal memory is failing
	bool checking_memory = false; // a check of it is running
	std::string version;
	std::string ftp_address; // empty while there's none
	std::string ftp_user, ftp_password;
	// The game's own cover or wide picture; nothing if it has none or it isn't loaded yet.
	std::function<std::optional<ImTextureRef>(const Game &, Art)> art;
	std::function<std::optional<ImTextureRef>(const Game &)> blurred_art; // to go behind a whole screen
};

enum class Power { None, OriginalMenu, Restart, Off };

// What a press asks of the launcher. Empty if nothing.
// A copy of a game's saves: its title ID, when it was made, and the drive it's from.
struct SavedOne {
	uint32_t title = 0;
	std::string when, place;
};

struct Request {
	const Game *play = nullptr; // good until the next set_library
	std::string favorite;       // the path of the game to turn it on or off for
	std::string kids_game;      // the same, for those of kids mode
	std::optional<bool> kids_all; // for all of them at once
	bool list_library = false;  // it wants set_library again
	Sound sound = Sound::None;
	bool save_settings = false;
	bool save_theme = false;
	bool list_themes = false;
	std::optional<ThemeFile> keep_theme; // one to make a file of, with this name
	std::string remove_theme; // a file
	bool save_profiles = false; // the controllers', which the plug-in's driver has
	bool new_password = false;
	bool check_memory = false;
	bool back_up_saves = false; // now
	std::optional<SavedOne> restore_save;
	std::string save_events; // the drive to copy the event log to
	bool check_update = false;
	bool install_update = false;
	bool author_picture = false;
	bool sign_in = false; // the console's own choice of profile
	Power power = Power::None;
	std::vector<std::pair<int, std::string>> list; // sides and the folders they're to show
	std::string find;                              // the drive to look for games in
	std::optional<FileJob> job;
	bool cancel_job = false;
	bool look_for_plugins = false;
	bool check_free_games = false;
	std::string install_plugin, remove_plugin, open_plugin; // by their ids
	std::string open_file; // with open_plugin
	bool look_at_servers = false; // those the settings have
	bool games_opened = false;    // so what the servers have is asked again
	bool look_for_covers = false; // in the settings' addresses, which are tried too
	bool try_covers = false; // only sees whether they work
	std::optional<std::pair<std::string, ServerGame>> download; // from a server
	std::optional<std::pair<std::string, ServerGame>> play_there; // straight from a server, with nothing downloaded
	std::string pause_download, resume_download, remove_download; // by their ids
	bool pause_downloads = false; // all of them
	bool list_images = false; // those to choose a cover from
	std::optional<std::pair<std::string, std::string>> cover; // a game's path and its new cover's, empty for the automatic one
};

struct LanguageFile {
	std::string code; // such as "pt-BR"
	Language texts;
};

// The screens: what's selected, how it moves and how it's drawn. It knows nothing of the console, so a PC draws it too.
class Interface {
public:
	enum Tab { Home, Games, Apps, Files, Plugins, Setup, Search, TAB_COUNT };

	// languages starts with English. console_language is a code, used until one is chosen.
	Interface(Theme theme, std::vector<LanguageFile> languages, std::string console_language, Settings settings);

	// Keeps what's selected on the same game, if it's still there.
	void set_library(const std::vector<Game> &games);
	void set_drives(const std::vector<Drive> &drives);
	// Of the profile signed in, by title ID.
	void set_achievements(std::map<uint32_t, Achievements> achievements) { achievements_ = std::move(achievements); }
	// Of the hard drive. True if what was told of it before is to be saved.
	bool set_drive_health(const DriveHealth &health);
	// The answer to list_images.
	void set_themes(std::vector<ThemeFile> users);
	void set_images(const std::vector<std::string> &images);
	// What a Request's list and find brought.
	void set_folder(int side, const std::string &folder, std::vector<FileEntry> entries);
	void set_found(const std::string &drive, std::vector<Game> games);
	// Of the job that's running; nothing when there's none.
	void set_progress(std::optional<FileProgress> progress);
	void set_update(const UpdateStatus &update) { update_ = update; }
	// What GitHub says of this version, in Markdown.
	void set_release_notes(std::shared_ptr<const std::string> notes);
	// Whether any is coming or waits to. Opening a game or an app then may freeze the console, so it asks to pause them.
	bool downloading() const;
	bool held_by_downloads(const std::string &title);
	// Over Home, once no one is pressing anything there.
	void show_news_of(std::string version) { news_waiting_ = std::move(version); }
	void set_news_seen(std::string version) { settings_.news_seen = std::move(version); }
	void set_plugins(const std::vector<Plugin> &installed, const std::vector<Plugin> &available);
	void set_free_games(std::vector<FreeGame> games);
	void set_plugin_status(const PluginStatus &status);
	void set_servers(std::vector<GameServer> servers, std::shared_ptr<const Shelf> shelf);
	CoversState covers_state(const std::string &address) const;
	// From an assistant. instead_of is one that's there, as it's shown, or nothing.
	Request add_covers(const std::string &address, const std::string &instead_of);
	// The settings, the theme, the addresses and the plug-ins, in JSON, with no password.
	std::string told() const;
	// Nothing if it's refused. The value is in JSON, and its name is such as "games.layout" or "theme.accent".
	std::optional<Request> change(std::string_view name, const std::string &value);
	std::optional<Request> change_theme(const std::string &json); // all of it, as in a file, with "background" for all that's behind
	std::optional<Request> use_theme(std::string_view name);
	std::optional<Request> keep_theme(const std::string &name);
	std::optional<Request> remove_theme(std::string_view name); // only one of the user's
	std::optional<Request> change_address(bool server, bool add, const std::string &address);
	std::optional<Request> change_plugin(std::string_view action, const std::string &id); // ON, OFF, INSTALL, REMOVE or OPEN
	void set_covers_state(const std::string &address, CoversState state) { covers_states_[address] = state; }
	// The controllers plug-in's driver, or null while it isn't loaded.
	void set_saves(bool taken, SaveBackupStatus status); // taken is whether a server takes them
	void set_controllers(ControllersLink *link);
	void set_downloads(std::vector<Download> downloads);
	// Shows a text, by its key, for a few seconds.
	// The games Home shows, the last played first.
	const std::vector<Game> &recent() const { return recent_; }
	void say(const char *key, std::initializer_list<std::string_view> values = {});
	// What it said since this was last asked, by the texts' names.
	std::vector<std::string> take_said() { return std::exchange(said_, {}); }
	Tab tab() const { return tab_; }

	// Takes the buttons just pressed.
	Request update(uint16_t pressed);
	bool update_ready() const { return update_.state == UpdateStatus::Available; }
	const Settings &settings() const { return settings_; }
	const std::string &language() const { return languages_[language_line_].code; }
	// After it stopped the console, or was removed.
	// Those with a newer version in the catalog.
	std::vector<std::string> plugins_to_update() const;
	// Whether B would close or leave something now, which it has to be held for. Going up a folder is at once.
	bool b_closes() const;
	void turn_off_plugin(const std::string &id);
	const Theme &theme() const { return theme_; }
	void draw(const Status &status, float width, float seconds);

private:
	static constexpr const char *TAB_NAMES[] = { "tab_home", "tab_games", "tab_apps", "tab_files", "tab_plugins", "tab_settings" };
	enum Section { Controllers, Look, Access, Tongue, General, Kids, Network, System, Credits, News, SECTION_COUNT };
	struct Grid {
		std::vector<Game> games;         // on the drives
		std::vector<const Game *> shown; // those and the servers', as the options and the search have them
		Placement placement;
		size_t selected = 0;
		float scroll = 0;
	};
	struct Tile {
		Box box;
		const Game *game = nullptr;
		Tab goes_to = Home;
	};
	// A line of an options panel: its texts' keys, which value is on, and what sets another.
	struct Option {
		const char *name;
		std::vector<const char *> values;
		int value;
		std::function<void(int)> set;
	};
	// A list that slides in from the side, of things to do.
	struct SheetItem {
		std::string text;
		bool warns = false;
		std::function<void(Request &)> run;
		std::string covers = {}, server = {}; // an address, to show how it did
	};
	struct Sheet {
		std::string title;
		// What's told above the items, which then go at the bottom.
		std::string facts, note;
		std::vector<std::string> steps;
		std::optional<Game> face; // whose wide picture goes behind the title
		std::vector<SheetItem> items;
		size_t selected = 0;
		bool shows_status = false;
		bool open = false;
		float shown = 0;
	};
	struct Dialog {
		std::string title, text, yes, no; // no is Cancel, if empty
		std::function<void(Request &)> run;
		bool on_yes = false;
	};
	struct NameEntry {
		std::string title, text, example, start; // start is what's left when all is cleared
		Keyboard keyboard;
		bool address = false; // rather than a file's name
		std::function<void(Request &, const std::string &)> run;
		bool live = false; // what's looked for in Games, found as it's typed
	};
	struct PinEntry {
		std::string title, note, digits;
		size_t at;
		std::function<void(Request &, const std::string &)> run;
	};
	struct Picker {
		bool background = false;
		Hsv color;
		Theme before;
	};
	struct Pane {
		std::string folder; // empty shows the drives
		std::vector<FileEntry> entries;
		size_t selected = 0;
		float scroll = 0;
		bool wanted = false, loading = false;
		std::string select; // the name to select once it's there
	};
	struct PlaceRow {
		enum Group { AGame, AnApp, AnEmulator, ARom, GROUPS };
		Game game;
		Group group = AGame;
		float line = 0; // on the list, where each group's title takes one too
		bool have = false; // on the hard drive already, if it's another drive's
	};
	struct PluginRow {
		Plugin plugin;
		bool installed = false;
		std::string update; // the newer version there is, or empty
	};
	struct Result {
		enum Kind { AGame, AnApp, ASection, AnOption };
		Kind kind;
		std::string name, where;
		std::string path;  // of the game or app
		Section section = Controllers;
		Tab tab = Home;
		size_t line = 0;
	};

	// interface.cpp
	uint32_t raised() const;
	uint32_t track(float share = 0) const; // on a card that's this much closer
	uint32_t lighter_surface(float share) const; // a card's, the closer it is
	float radius() const { return static_cast<float>(theme_.corner_radius); }
	float small_radius() const { return radius() * 0.6f; }
	// Of something that's round as the theme comes, half its height being most.
	float round(float most) const { return std::min(most, most * radius() / 16); }
	// Of what goes round a box by some distance: straight corners stay so.
	static float outer(float corner, float by) { return corner > 0 ? corner + by : 0; }
	bool covered() const; // whether a panel, a sheet or a dialog has the buttons
	void go_to(Tab tab);
	void draw_screens(Canvas &canvas, const Status &status, float seconds);
	std::vector<Option> options(Tab tab);
	void arrange(Grid &grid, const std::string &selected);
	void arrange_all();
	const Game *find(const std::string &path) const;
	const Game *selected_game() const;
	std::string selected_path() const; // in Games
	const Game *shown_game(const std::string &path) const;
	void ask(std::string title, std::string text, std::string yes, std::function<void(Request &)> run, std::string no = {});
	void ask_name(std::string title, std::string text, std::function<void(Request &, const std::string &)> run);
	void choose_covers(Request &request, size_t selected = 0);
	static uint32_t state_color(CoversState state);
	void draw_state(Canvas &canvas, float x, float y, CoversState state) const;
	void ask_address(std::string title, std::function<void(Request &, const std::string &)> run, std::string now = {}, std::string example = {}, std::string start = {});
	void ask_covers(size_t at);
	void open_covers(size_t at);
	void ask_delete(const Game &game);
	void open_menu();
	void open_sheet(Sheet sheet);
	void play(const Game &game, Request &request);
	void update_panel(uint16_t pressed, Request &request);
	void update_sheet(uint16_t pressed, Request &request);
	void update_dialog(uint16_t pressed, Request &request);
	void update_name(uint16_t pressed, Request &request);
	void update_details(uint16_t pressed, Request &request);
	enum DetailsAction { Play, Favorite, ChooseCover, RestoreSave, MoveGame, DeleteGame };
	std::vector<DetailsAction> details_actions(const Game &game) const;
	const std::vector<SaveVersion> *saves_of(const Game &game) const; // nullptr if there are none
	void open_saves(const Game &game);
	std::string saves_text() const;
	void update_games(uint16_t pressed, Request &request);
	bool move_to_bar(uint16_t pressed);
	std::string bytes_text(uint64_t bytes) const;
	std::string size_text(const Game &game) const;
	std::string time_text(const Game &game) const;
	std::string date_text(const Game &game, int64_t now) const;
	std::string day_text(int64_t when, int64_t now) const;
	std::string kind_text(const Game &game) const;
	std::string drive_name(const Drive &drive) const;
	std::string free_text(const Drive &drive) const;
	// The focus goes to this card, which comes closer as the one before goes back, as fast as the theme's transitions.
	void choose_card(Lift &cards, size_t at, bool at_once = false);
	// What's drawn until canvas.unzoom() is a card, this much of the way closer. most is how far its longer side may grow.
	void begin_card(Canvas &canvas, const Box &box, float share, float most = 30) const;
	// The same, for one with a surface of its own, which gets lighter.
	void begin_surface(Canvas &canvas, const Box &box, float share, float most = 30) const;
	// Where the focus is on its way to a line, in whatever list the tab has.
	const Box &line_ring(const Box &line) { return line_ring_.follow(line, 16 * static_cast<int>(tab_) + static_cast<int>(section_), frame_, seconds_); }
	// lit is on a line that has the focus.
	void toggle(Canvas &canvas, const Box &track, bool on, bool lit, Elastic &knob) const;
	void meter(Canvas &canvas, const Box &box, float share, uint32_t color, float closer = 0) const;
	void button(Canvas &canvas, const Box &box, const std::string &text, bool on) const;
	std::optional<ImTextureRef> own_art(const Game &game, Art art) const { return art_ ? art_(game, art) : std::nullopt; }
	// Dimmed if the game isn't here yet.
	void cover(Canvas &canvas, const Box &box, const Game &game, float corner, ImDrawFlags corners, bool name, float strip = 0) const;
	void enter_screen(Canvas &canvas, int mark, float seconds);
	void draw_bar(Canvas &canvas, const Status &status) const;
	void draw_hints(Canvas &canvas, const Status &status) const;
	std::map<uint32_t, Achievements> achievements_;
	const Achievements *achievements_in(const Game &game) const; // nullptr if the profile has none of it
	void draw_backdrop(Canvas &canvas, const Game &chosen, float seconds);
	static constexpr float PLAY_REACH = 29; // half of the play button
	void draw_home(Canvas &canvas, const Status &status);
	void draw_play(Canvas &canvas, float x, float y, float share) const;
	void draw_game_card(Canvas &canvas, const Box &box, const Game &game, const Status &status, float share, bool plays) const;
	void draw_space(Canvas &canvas, const Box &bar, const Drive &drive, float closer, bool named = true) const;
	void draw_app_icons(Canvas &canvas, const Box &box);
	void draw_app_icon(Canvas &canvas, const Box &icon, const Game &app) const;
	void draw_grid(Canvas &canvas, Grid &grid, const Status &status, float seconds);
	void draw_apps(Canvas &canvas, float seconds);
	void draw_row(Canvas &canvas, const Box &box, const Game &game, bool selected, const Status &status) const;
	void draw_facts(Canvas &canvas, const Game &game, const Status &status, float x, float y, float column, float size) const;
	void draw_details(Canvas &canvas, const Game &game, const Status &status);
	void draw_side(Canvas &canvas, float shown, bool left = false) const;
	void draw_panel(Canvas &canvas, float seconds);
	void draw_sheet(Canvas &canvas, const Status &status, float seconds);
	void draw_dialog(Canvas &canvas) const;
	void draw_name(Canvas &canvas) const;
	void draw_message(Canvas &canvas, float seconds);
	std::vector<Tile> home_tiles() const;
	Grid &grid() { return tab_ == Apps ? apps_ : games_; }

	// setup.cpp
	void update_setup(uint16_t pressed, Request &request);
	void update_look(uint16_t pressed, Request &request);
	void update_picker(uint16_t pressed, Request &request);
	void enter_look();
	void enter_themes();
	bool has_look(const Theme &theme) const;
	bool can_save_look() const { return section_ == Look && inside_ && !has_look(kept_look()); }
	void save_look();
	void choose_theme(size_t at, Request &request);
	bool update_themes(uint16_t pressed, Request &request);
	float draw_themes(Canvas &canvas, float top) const;
	Box theme_box(float top) const; // of the one that has the focus
	void next_look_line();
	void undo_look();
	void open_picker(bool background);
	void apply_picker();
	void choose_language(size_t index);
	void draw_setup(Canvas &canvas, const Status &status);
	bool testing() const;
	bool can_map() const { return controllers_ && !mappable_.empty(); }
	void open_pad_sheet(int place, size_t selected = 0);
	void map(int place, std::optional<PadOutput> only);
	void stop_mapping();
	void follow_mapping(const Status &status, float seconds);
	void draw_mapping(Canvas &canvas) const;
	void draw_controllers(Canvas &canvas, const Status &status) const;
	void draw_look(Canvas &canvas, float seconds);
	void outline_look(Canvas &canvas, const Box &box, float corner, uint32_t color) const;
	void draw_picker(Canvas &canvas) const;
	void draw_language(Canvas &canvas) const;
	void draw_news(Canvas &canvas) const;
	void list_notes();
	void watch_news(float seconds);
	void update_release(uint16_t pressed, Request &request);
	void draw_release(Canvas &canvas) const;
	void draw_credits(Canvas &canvas, const Status &status) const;
	void update_general(uint16_t pressed, Request &request);
	void draw_general(Canvas &canvas);
	void update_access(uint16_t pressed, Request &request);
	void draw_access(Canvas &canvas);

	// kids.cpp
	size_t kids_games() const;
	void ask_pin(const char *title, std::function<void(Request &, const std::string &)> run, const char *note = nullptr);
	void create_pin(std::function<void(Request &)> then);
	void set_kids(bool on, Request &request);
	void leave_kids();
	void update_pin(uint16_t pressed, Request &request);
	void draw_pin(Canvas &canvas) const;
	void update_kids(uint16_t pressed, Request &request);
	void draw_kids(Canvas &canvas);

	float passing_ = 0; // how long it has been, in seconds
	struct PassingText {
		std::vector<std::string> of;
		bool veiled = false;
		std::string text;
		float width = 0;
	};
	void draw_passing(Canvas &canvas, const Box &place, uint32_t color, const PassingText &text) const;
	PassingText passing_texts_[2]; // the covers' addresses and the servers', made again only when they change
	// The console's temperatures and how much of its memory was in use, in the last three minutes.
	static constexpr size_t SAMPLES = 90;
	static constexpr float SAMPLE_SECONDS = 2;
	std::array<std::array<float, 4>, SAMPLES> samples_ = {};
	size_t sample_next_ = 0, sample_count_ = 0;
	float sample_part_ = 0; // of the one that's to come
	void follow_console(const Status &status, float seconds);
	void draw_heat(Canvas &canvas, const Box &box, const Heat &heat) const;
	void update_fan(uint16_t pressed, Request &request);
	void draw_fan(Canvas &canvas, const Box &box, bool lit, Elastic &knob) const;
	void draw_memory(Canvas &canvas, const Box &box, uint64_t used, uint64_t total) const;
	void draw_alarm(Canvas &canvas, const char *title, const char *note) const;
	void draw_drive(Canvas &canvas, const Box &box, const Drive &drive, bool failing) const;
	void draw_network(Canvas &canvas, const Status &status);
	void draw_system(Canvas &canvas, const Status &status) const;
	std::string version_text(const std::string &running) const;

	// files.cpp
	void update_files(uint16_t pressed, Request &request);
	void update_places(uint16_t pressed, Request &request);
	void update_folders(uint16_t pressed, Request &request);
	void open_file(Request &request);
	void open_file_sheet();
	void transfer(FileAction action, Request &request);
	void copy_marked(Request &request);
	// moving.cpp
	void open_moving(const Game &game);
	std::vector<const Drive *> moving_targets() const;
	void update_moving(uint16_t pressed, Request &request);
	void draw_moving(Canvas &canvas, float seconds);
	void want_files(Request &request);
	const Drive *hard_drive() const;
	const Drive *place() const;
	void list_place();
	bool on_hard_drive(const Game &game) const;
	std::string drive_title(const std::string &folder) const;
	void draw_files(Canvas &canvas, float seconds);
	void draw_places(Canvas &canvas, float seconds);
	void draw_folders(Canvas &canvas, float seconds);
	void draw_progress(Canvas &canvas, const Box &box) const;

	// plugins.cpp
	bool is_on(const Plugin &plugin) const;
	void open_plugin_sheet(const PluginRow &row);
	// The one that Apps shows as this app, if it's one.
	const PluginRow *plugin_of(const Game &app) const;
	void list_plugin_apps();
	Sheet about(const PluginRow &row) const;
	void open_app_sheet(const PluginRow &row);
	void open_plugin(const PluginRow &row, Request &request, const std::string &file = "");
	// free_games.cpp
	void draw_free_banner(Canvas &canvas, const Box &box, float share);
	void update_free_games(uint16_t pressed, Request &request);
	void draw_free_games(Canvas &canvas, float seconds);
	const Game *on_drive(const FreeGame &game) const;
	bool plays(const std::string &system) const;
	size_t before_plugins() const { return free_games_.empty() ? 0 : 1; } // the free games' own banner
	void update_plugins(uint16_t pressed, Request &request);
	void draw_plugins(Canvas &canvas, float seconds);

	// servers.cpp
	const Download *download_of(std::string_view id) const;
	// Its download, until it's done.
	const Download *coming(const Game &game) const;
	void list_coming();
	void follow_downloads(float seconds);
	float filled(const Game &game) const;
	void draw_edge(Canvas &canvas, const Box &box, float share, bool going) const;
	GamesShown games_shown() const;
	void list_games();
	void bring(const Game &game, Request &request);
	void open_offer(const Game &game);
	const Game *came_to_play();
	void add_download_items(Sheet &sheet, const Download &download) const;
	std::string server_name(const Game &game) const;
	// What may say who or where the user is, such as an address: dots, always as many, if they chose to hide it.
	std::string veiled(std::string text) const;
	std::string speed_text(uint64_t speed) const;
	std::string download_text(const Download &download) const;
	void draw_offer(Canvas &canvas, const Box &box, const Game &game, bool to_the_end) const;
	void ask_search();
	void look_for(const std::string &text);
	void draw_search_bar(Canvas &canvas, const Box &box, float end) const;
	void load_ahead(size_t from, size_t to);
	static int rank(GameServer::State state);

	// transfers.cpp
	const Download *main_download() const;
	void follow_speed(float seconds);
	void follow_off(float seconds);
	void update_transfers(uint16_t pressed, Request &request);
	std::string left_text(const Download &download) const;
	void draw_speeds(Canvas &canvas, const Box &box, float seconds);
	void draw_transfers(Canvas &canvas, float seconds);

	// servers.cpp, of the servers themselves
	static CoversState state_of(GameServer::State state);
	const GameServer *server_at(const std::string &url) const;
	void add_server();
	void choose_servers(size_t selected = 0);

	// finder.cpp
	void build_index();
	void search();
	void update_search(uint16_t pressed, Request &request);
	void open_result(const Result &result, Request &request);
	void draw_keys(Canvas &canvas, float x, float y, const Keyboard &keyboard, bool focused, const std::vector<bool> &lit) const;
	void draw_search(Canvas &canvas);

	std::string to_play_; // the path on the drive of what was asked to play once it's downloaded, and its ID while it isn't
	std::string to_play_id_;
	bool library_changed_ = false, games_opened_ = false;
	Theme theme_;
	std::vector<LanguageFile> languages_;
	std::string console_language_;
	Texts texts_;
	Settings settings_;
	Tab tab_ = Home;
	Grid games_, apps_;
	std::vector<Game> recent_; // the last played, then those the options put beside it
	size_t home_selected_ = 0;
	std::string details_; // the path of the game whose details show, or empty
	size_t details_line_ = 0;
	bool panel_open_ = false;
	float panel_shown_ = 0; // from 0, away, to 1
	size_t panel_line_ = 0;
	Sheet sheet_;
	std::optional<Dialog> dialog_;
	std::optional<NameEntry> name_;
	std::string message_;
	std::vector<std::string> said_;
	float message_left_ = 0;
	std::map<std::string, CoversState> covers_states_;
	bool covers_tried_ = false;
	std::optional<DriveHealth> drive_health_;
	bool saves_taken_ = false;
	SaveBackupStatus saves_;
	int64_t now_ = 0;
	Elastic general_knobs_[9], access_knobs_[4], ftp_knob_, assistants_knob_, saves_knob_, off_knob_;
	Elastic line_ring_; // where the focus is on its way to the one selected
	Lift cards_, panel_cards_;
	bool cards_placed_ = false;
	uint32_t frame_ = 0;
	float seconds_ = 0; // since the last frame

	Section section_ = Controllers;
	bool inside_ = false; // the focus is in the section rather than on the list of them
	size_t look_line_ = 0, look_at_ = 0;
	std::vector<ThemeFile> themes_ = own_themes(); // and the user's
	size_t theme_at_ = 0; // the last is to save this one
	float look_scroll_ = 0;
	std::optional<Theme> look_before_; // the one confirmed, while another is shown
	size_t general_line_ = 0, access_line_ = 0, kids_line_ = 0;
	float kids_scroll_ = 0, kids_scroll_to_ = 0;
	Lift kids_cards_;
	std::optional<PinEntry> pin_;
	int pin_wrong_ = 0;
	float pin_waits_ = 0; // seconds until the next try
	// The one chosen, while high contrast draws with another.
	std::optional<Theme> own_look_;
	const Theme &kept_look() const { return look_before_ ? *look_before_ : own_look_ ? *own_look_ : theme_; }
	std::vector<size_t> focus() const;
	Sound sound_of(uint16_t pressed, const std::vector<size_t> &before) const;
	std::shared_ptr<const std::string> notes_text_;
	std::vector<std::string> notes_; // of this version, in the language that's on
	std::string news_waiting_, news_open_; // the version whose news are to be shown, and that are
	bool news_on_all_ = false;
	float quiet_ = 0; // seconds since a button was pressed
	ControllersLink *controllers_ = nullptr;
	std::vector<int> mappable_; // the places of those it drives, as last drawn
	std::optional<PadMapping> mapping_;
	int mapping_place_ = 0;
	bool profiles_changed_ = false;
	bool plugin_was_there_ = false; // the one being installed
	// The screen last drawn, and for how long the one that took its place has been coming in.
	Tab drawn_tab_ = Home;
	std::string drawn_details_;
	float entering_ = 1; // in seconds
	float entering_side_ = 1;
	bool about_shown_ = false;
	size_t language_line_ = 0, network_line_ = 0;
	std::optional<Picker> picker_;

	std::vector<Drive> drives_;
	size_t place_ = 0;
	bool in_place_ = false;
	std::vector<PlaceRow> place_rows_; // the chosen place's, made again when something it depends on changes
	size_t place_line_ = 0;
	float place_scroll_ = 0;
	std::set<std::string> marks_;
	std::map<std::string, std::vector<Game>> found_; // by the drive's root
	std::string finding_;
	Pane panes_[2];
	std::string moving_; // the path of the game that's to go to another drive
	size_t move_to_ = 0;
	Tab moving_from_ = Home; // the tab it was asked in
	int side_ = 0;
	std::optional<FileProgress> progress_;
	UpdateStatus update_;

	std::vector<PluginRow> plugins_;
	PluginStatus plugin_status_;
	size_t plugin_ = 0; // of the lines, the free games' first
	std::vector<FreeGame> free_games_;
	std::optional<ImTextureRef> free_picture_;
	bool in_free_games_ = false;
	size_t free_game_ = 0;
	float free_scroll_ = 0;
	QrCode code_; // of the chosen one's page
	std::string code_of_;
	float plugin_scroll_ = 0;

	std::vector<GameServer> servers_;
	std::vector<Download> downloads_;
	std::shared_ptr<const Shelf> shelf_ = make_shelf({});
	std::vector<Game> coming_; // what's being brought
	bool transfers_open_ = false;
	float transfers_shown_ = 0; // from 0, away, to 1
	size_t transfer_ = 0; // past the last is the choice to turn the console off
	bool off_when_done_ = false; // never kept: only for the downloads there are now
	bool off_asked_ = false, off_due_ = false;
	float off_in_ = 0; // seconds, once they're over
	SpeedHistory speeds_;
	float speed_scale_ = 0; // what the graph's top stands for
	std::map<std::string, float, std::less<>> filled_; // how much of each one's cover has its colors, by ID
	size_t ahead_ = 0; // the next cover to ask for before it's in sight
	float sheen_ = 0; // where the light that goes down them is, from 0 to 1
	std::string looking_for_;
	bool in_bar_ = false; // the focus is on the search bar over the games

	SearchIndex index_;
	std::vector<Result> entries_;
	std::vector<size_t> results_;
	std::vector<bool> leads_;
	std::string query_;
	Keyboard keyboard_;
	bool in_results_ = false;
	size_t result_ = 0;
	std::function<std::optional<ImTextureRef>(const Game &, Art)> art_;
	std::function<std::optional<ImTextureRef>(const Game &)> blurred_art_;
	// The games whose pictures are behind the showcase: one gives its place to the next.
	std::optional<Game> backdrop_, backdrop_before_;
	float backdrop_share_ = 1, backdrop_waits_ = 0;
};

} // namespace x360
