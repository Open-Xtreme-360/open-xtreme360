// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/interface.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iterator>

#include "core/navigation.h"
#include "core/text.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr size_t RECENT = 3;

constexpr uint32_t NO_COVER = 0x3A3F40, NO_COVER_ICON = 0x868D8E;

uint32_t art_seed(const Game &game)
{
	uint32_t seed = game.title_id;
	for (const char c : game.name)
		seed = seed * 31 + static_cast<unsigned char>(c);
	return seed;
}

uint32_t lighter(uint32_t color, uint32_t by)
{
	uint32_t result = 0;
	for (int shift = 0; shift < 24; shift += 8)
		result |= std::min(255u, (color >> shift & 0xFF) + by) << shift;
	return result;
}

} // namespace

// A step above the surface, for what sits on it, and one more for the marks on that.
uint32_t Interface::raised() const { return lighter(theme_.surface, 18); }
uint32_t Interface::track() const { return lighter(theme_.surface, 41); }

Interface::Interface(Theme theme, std::vector<LanguageFile> languages, std::string console_language, Settings settings)
	: theme_(std::move(theme)), languages_(std::move(languages)), console_language_(std::move(console_language)), texts_({}, {}),
	  settings_(std::move(settings))
{
	const std::string &wanted = settings_.language.empty() ? console_language_ : settings_.language;
	for (size_t i = 0; i < languages_.size(); i++) {
		if (languages_[i].code == wanted)
			language_line_ = i;
	}
	texts_ = Texts(languages_[0].texts, languages_[language_line_].texts);
}

bool Interface::covered() const { return panel_open_ || sheet_.open || dialog_ || name_ || picker_; }

void Interface::go_to(Tab tab)
{
	tab_ = tab;
	inside_ = in_place_ = in_results_ = false;
	details_.clear();
	ring_placed_ = false;
	if (tab == Search) {
		query_.clear();
		keyboard_ = {};
		build_index();
		search();
	}
}

void Interface::say(const char *key, std::initializer_list<std::string_view> values)
{
	constexpr float SECONDS = 4;
	message_ = texts_.get(key, values);
	message_left_ = SECONDS;
}

const Game *Interface::find(const std::string &path) const
{
	for (const Grid *const grid : { &games_, &apps_ }) {
		for (const Game &game : grid->games) {
			if (game.path == path)
				return &game;
		}
	}
	return nullptr;
}

const Game *Interface::selected_game() const
{
	if (tab_ == Home)
		return home_selected_ < recent_.size() ? &recent_[home_selected_] : nullptr;
	const Grid &grid = tab_ == Apps ? apps_ : games_;
	return grid.selected < grid.games.size() ? &grid.games[grid.selected] : nullptr;
}

// Puts the games in order and in place, with the one at this path selected if it's among them.
void Interface::arrange(Grid &grid, const std::string &selected)
{
	const bool games = &grid == &games_;
	if (games)
		sort_games(grid.games, settings_.sort, settings_.reversed, settings_.favorites_first);
	else
		sort_games(grid.games, settings_.apps_sort, false, false);
	const std::vector<size_t> groups = games && settings_.by_platform ? group_by_platform(grid.games) : std::vector<size_t>();
	const auto same = std::find_if(grid.games.begin(), grid.games.end(), [&](const Game &g) { return g.path == selected; });
	if (same != grid.games.end())
		grid.selected = static_cast<size_t>(same - grid.games.begin());
	grid.selected = std::min(grid.selected, grid.games.empty() ? 0 : grid.games.size() - 1);
	grid.placement = !groups.empty() ? place_groups(settings_.layout, settings_.size, groups, settings_.show_names)
		: games ? place_games(settings_.layout, settings_.size, grid.games.size(), settings_.show_names)
						   : place_apps(settings_.apps_list, grid.games.size());
}

void Interface::set_library(const std::vector<Game> &games)
{
	const auto fill = [&](Grid &grid, bool apps) {
		const std::string selected = grid.selected < grid.games.size() ? grid.games[grid.selected].path : "";
		grid.games.clear();
		std::copy_if(games.begin(), games.end(), std::back_inserter(grid.games),
			[apps](const Game &game) { return is_app(game) == apps; });
		arrange(grid, selected);
	};
	fill(games_, false);
	fill(apps_, true);
	arrange_all();
	home_selected_ = std::min(home_selected_, home_tiles().size() - 1);
	if (!details_.empty() && !find(details_))
		details_.clear();
	if (tab_ == Search) {
		build_index();
		search();
	}
}

// After a change to the options: the games keep their selection.
void Interface::arrange_all()
{
	for (Grid *const grid : { &games_, &apps_ })
		arrange(*grid, grid->selected < grid->games.size() ? grid->games[grid->selected].path : "");
	recent_ = games_.games;
	sort_games(recent_, SortOrder::LastPlayed, false, false);
	if (settings_.home_side != HomeSide::Recent && recent_.size() > 1) {
		std::vector<Game> side(recent_.begin() + 1, recent_.end());
		if (settings_.home_side == HomeSide::Favorites)
			std::erase_if(side, [](const Game &game) { return !game.favorite; });
		else
			sort_games(side, SortOrder::PlayTime, false, false);
		recent_.resize(1);
		recent_.insert(recent_.end(), side.begin(), side.end());
	}
	recent_.resize(std::min(recent_.size(), RECENT));
	// With few games, the apps last used take the places left.
	std::vector<Game> apps = apps_.games;
	sort_games(apps, SortOrder::LastPlayed, false, false);
	recent_.insert(recent_.end(), apps.begin(), apps.begin() + static_cast<std::ptrdiff_t>(std::min(apps.size(), RECENT - recent_.size())));
	list_place();
}

// The last played, in the design's places, then where to go next.
std::vector<Interface::Tile> Interface::home_tiles() const
{
	constexpr Box PLACES[RECENT] = { { LEFT, 116, 566, 344 }, { 642, 116, 281, 344 }, { 935, 116, 281, 344 } };
	std::vector<Tile> tiles;
	for (size_t i = 0; i < recent_.size(); i++)
		tiles.push_back({ PLACES[i], &recent_[i], Home });
	// With fewer than fit, the last goes on to the edge.
	if (!tiles.empty())
		tiles.back().box.w = RIGHT - tiles.back().box.x;
	const float top = recent_.empty() ? 116.0f : 472.0f;
	tiles.push_back({ { LEFT, top, 566, 148 }, nullptr, Games });
	tiles.push_back({ { 642, top, 574, 148 }, nullptr, Apps });
	return tiles;
}

// Each screen's, its values' names by their keys. A choice applies at once.
std::vector<Interface::Option> Interface::options(Tab tab)
{
	static const std::vector<const char *> DIRECTIONS[] = { { "direction_az", "direction_za" }, { "direction_newest", "direction_oldest" },
		{ "direction_largest", "direction_smallest" }, { "direction_largest", "direction_smallest" } };
	Settings &s = settings_;
	const auto choice = [](const char *name, std::vector<const char *> values, auto &value) {
		return Option{ name, std::move(values), static_cast<int>(value),
			[&value](int to) { value = static_cast<std::remove_reference_t<decltype(value)>>(to); } };
	};
	switch (tab) {
	case Home: return { choice("option_home_side", { "home_recent", "home_favorites", "home_most_played" }, s.home_side) };
	case Games: {
		std::vector<Option> lines = {
			choice("option_layout", { "layout_covers", "layout_mosaic", "layout_showcase", "layout_list" }, s.layout),
			choice("option_size", { "size_small", "size_medium", "size_large" }, s.size),
			choice("option_sort", { "sort_name", "game_last_time", "game_play_time", "game_space" }, s.sort),
			choice("option_direction", DIRECTIONS[static_cast<int>(s.sort)], s.reversed),
			choice("option_favorites_first", { "state_no", "state_yes" }, s.favorites_first),
			choice("option_group", { "group_none", "group_platform" }, s.by_platform),
		};
		if (s.layout == Layout::Covers || s.layout == Layout::Mosaic)
			lines.push_back(choice("option_names", { "state_hide", "state_show" }, s.show_names));
		return lines;
	}
	case Apps:
		return { choice("option_layout", { "layout_blocks", "layout_list" }, s.apps_list),
			choice("option_sort", { "sort_name", "game_last_time" }, s.apps_sort) };
	case Files:
		return { choice("option_files_view", { "files_by_place", "files_by_folder" }, s.files_by_folder),
			choice("option_sort", { "option_size", "sort_name" }, s.files_by_name),
			choice("option_system_partitions", { "state_hidden", "state_visible" }, s.system_partitions) };
	default: return {};
	}
}

// Every change shows at once behind the panel.
void Interface::update_panel(uint16_t pressed, Request &request)
{
	std::vector<Option> lines = options(tab_);
	if (pressed & BUTTON_UP && panel_line_ > 0)
		panel_line_--;
	if (pressed & BUTTON_DOWN && panel_line_ + 1 < lines.size())
		panel_line_++;
	const Settings before = settings_;
	const Option &line = lines[panel_line_];
	const int count = static_cast<int>(line.values.size());
	if (pressed & (BUTTON_RIGHT_SHOULDER | BUTTON_RIGHT))
		line.set((line.value + 1) % count);
	else if (pressed & (BUTTON_LEFT_SHOULDER | BUTTON_LEFT))
		line.set((line.value + count - 1) % count);
	if (pressed & BUTTON_Y) {
		// Only this screen's.
		settings_ = {};
		std::vector<int> values;
		for (const Option &option : options(tab_))
			values.push_back(option.value);
		settings_ = before;
		for (size_t i = 0; i < values.size() && i < options(tab_).size(); i++)
			options(tab_)[i].set(values[i]);
	}
	if (settings_ != before) {
		arrange_all();
		panel_line_ = std::min(panel_line_, options(tab_).size() - 1);
		home_selected_ = std::min(home_selected_, home_tiles().size() - 1);
		ring_placed_ = false;
		request.save_settings = true;
	}
	if (pressed & BUTTON_B)
		panel_open_ = false;
}

void Interface::ask(std::string title, std::string text, std::string yes, std::function<void(Request &)> run)
{
	dialog_ = Dialog{ std::move(title), std::move(text), std::move(yes), std::move(run), false };
}

void Interface::update_dialog(uint16_t pressed, Request &request)
{
	if (pressed & (BUTTON_LEFT | BUTTON_RIGHT))
		dialog_->on_yes = !dialog_->on_yes;
	if (pressed & BUTTON_B || (pressed & BUTTON_A && !dialog_->on_yes)) {
		dialog_.reset();
	} else if (pressed & BUTTON_A) {
		const Dialog dialog = *std::exchange(dialog_, std::nullopt);
		dialog.run(request);
	}
}

void Interface::ask_name(std::string title, std::string text, std::function<void(Request &, const std::string &)> run)
{
	name_ = NameEntry{ std::move(title), std::move(text), {}, false, std::move(run) };
}

void Interface::ask_address(std::string title, std::function<void(Request &, const std::string &)> run)
{
	name_ = NameEntry{ std::move(title), "", {}, true, std::move(run) };
}

void Interface::update_name(uint16_t pressed, Request &request)
{
	const bool address = name_->address;
	const size_t BYTES_MAX = address ? 200 : 42;
	for (const uint16_t direction : { BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT }) {
		if (pressed & direction)
			(void)name_->keyboard.step(direction);
	}
	std::string &text = name_->text;
	if (pressed & BUTTON_A) {
		// Words start with a capital.
		const bool starts = !address && (text.empty() || text.back() == ' ');
		const size_t size = text.size();
		name_->keyboard.press(text, BYTES_MAX);
		if (starts && text.size() > size && text.back() >= 'a' && text.back() <= 'z')
			text.back() = static_cast<char>(text.back() - 32);
	}
	if (pressed & BUTTON_X)
		Keyboard::erase(text);
	if (pressed & BUTTON_Y && address)
		name_->keyboard.symbols = !name_->keyboard.symbols;
	if (pressed & BUTTON_B) {
		name_.reset();
	} else if (pressed & BUTTON_START) {
		std::string wanted = text;
		while (wanted.ends_with(' '))
			wanted.pop_back();
		if (address)
			wanted = server_url(wanted);
		if (address ? wanted.empty() : !is_file_name(wanted))
			return say(address ? "address_invalid" : "name_invalid");
		const NameEntry entry = *std::exchange(name_, std::nullopt);
		entry.run(request, wanted);
	}
}

void Interface::open_sheet(Sheet sheet)
{
	sheet.open = true;
	sheet.shown = sheet.shows_status == sheet_.shows_status ? sheet_.shown : 0;
	sheet_ = std::move(sheet);
}

void Interface::update_sheet(uint16_t pressed, Request &request)
{
	if (pressed & BUTTON_UP && sheet_.selected > 0)
		sheet_.selected--;
	if (pressed & BUTTON_DOWN && sheet_.selected + 1 < sheet_.items.size())
		sheet_.selected++;
	if (pressed & (BUTTON_B | BUTTON_BACK)) {
		sheet_.open = false;
	} else if (pressed & BUTTON_A && !sheet_.items.empty()) {
		sheet_.open = false;
		// A copy, as what it does may open another sheet.
		const std::function<void(Request &)> run = sheet_.items[sheet_.selected].run;
		if (run)
			run(request);
	}
}

// The launcher's own, for what the Xbox menu has in a smaller picture.
void Interface::open_menu()
{
	const auto leave = [this](const char *title, Power power) {
		return [this, title, power](Request &request) {
			if (!progress_ || progress_->finished)
				request.power = power;
			else
				ask(texts_.get(title), texts_.get("leave_while_copying"), texts_.get(title), [power](Request &r) { r.power = power; });
		};
	};
	Sheet sheet;
	sheet.shows_status = true;
	sheet.items = {
		{ texts_.get("menu_continue"), false, {} },
		{ texts_.get("menu_profile"), false, [](Request &request) { request.sign_in = true; } },
		{ texts_.get("menu_original"), false, leave("menu_original", Power::OriginalMenu) },
		{ texts_.get("menu_restart"), false, leave("menu_restart", Power::Restart) },
		{ texts_.get("menu_off"), true, leave("menu_off", Power::Off) },
	};
	open_sheet(std::move(sheet));
}

void Interface::ask_delete(const Game &game)
{
	ask(texts_.get("game_delete"), texts_.get("game_delete_confirm", { game.name }), texts_.get("action_delete"),
		[this, game](Request &request) {
			request.job = FileJob{ FileAction::Delete, game_files(game) };
			details_.clear();
		});
}

// Starting a game ends the launcher, and with it what it's copying.
void Interface::play(const Game &game, Request &request)
{
	if (!progress_ || progress_->finished) {
		request.play = &game;
		return;
	}
	ask(game.name, texts_.get("leave_while_copying"), texts_.get("action_play"),
		[this, path = game.path](Request &r) { r.play = find(path); });
}

void Interface::update_details(uint16_t pressed, Request &request)
{
	constexpr size_t LINES = 3;
	if (pressed & BUTTON_UP && details_line_ > 0)
		details_line_--;
	if (pressed & BUTTON_DOWN && details_line_ + 1 < LINES)
		details_line_++;
	ring_placed_ = false;
	const Game *const game = find(details_);
	if (pressed & BUTTON_B || !game)
		details_.clear();
	else if (pressed & BUTTON_A && details_line_ == 0)
		request.favorite = details_;
	else if (pressed & BUTTON_A && details_line_ == 1)
		request.list_images = true;
	else if (pressed & BUTTON_A)
		ask_delete(*game);
}

void Interface::set_images(const std::vector<std::string> &images)
{
	if (details_.empty() || covered())
		return;
	if (images.empty())
		return say("cover_none");
	Sheet sheet;
	sheet.title = texts_.get("game_cover");
	const auto choose = [game = details_](const std::string &image) { return [game, image](Request &request) { request.cover = { game, image }; }; };
	sheet.items.push_back({ texts_.get("cover_automatic"), false, choose("") });
	for (const std::string &image : images)
		sheet.items.push_back({ image.substr(image.rfind('/') + 1), false, choose(image) });
	open_sheet(std::move(sheet));
}

Request Interface::update(uint16_t pressed)
{
	Request request;
	request.save_profiles = std::exchange(profiles_changed_, false);
	if (mapping_) {
		// Another controller's, as this one's are kept from everything.
		if (pressed & BUTTON_B)
			stop_mapping();
		return request;
	}
	if (testing()) {
		// Every other button only lights up.
		if (pressed & BUTTON_B)
			inside_ = false;
		return request;
	}
	if (dialog_) {
		update_dialog(pressed, request);
	} else if (name_) {
		update_name(pressed, request);
	} else if (sheet_.open) {
		update_sheet(pressed, request);
	} else if (picker_) {
		update_picker(pressed, request);
	} else if (panel_open_) {
		update_panel(pressed, request);
	} else if (pressed & BUTTON_BACK) {
		open_menu();
	} else if (!details_.empty()) {
		update_details(pressed, request);
	} else if (pressed & (BUTTON_RIGHT_SHOULDER | BUTTON_LEFT_SHOULDER)) {
		go_to(static_cast<Tab>((tab_ + (pressed & BUTTON_RIGHT_SHOULDER ? 1 : TAB_COUNT - 1)) % TAB_COUNT));
	} else if (pressed & BUTTON_START && !options(tab_).empty()) {
		panel_open_ = true;
		panel_line_ = 0;
	} else {
		switch (tab_) {
		case Files: update_files(pressed, request); break;
		case Downloads: update_downloads(pressed, request); break;
		case Plugins: update_plugins(pressed, request); break;
		case Setup: update_setup(pressed, request); break;
		case Search: update_search(pressed, request); break;
		default: update_games(pressed, request); break;
		}
	}
	want_files(request);
	return request;
}

void Interface::update_games(uint16_t pressed, Request &request)
{
	if (pressed & BUTTON_B && tab_ != Home)
		return go_to(Home);
	if (tab_ == Home) {
		const std::vector<Tile> tiles = home_tiles();
		const size_t below = tiles.size() - 2;
		size_t &at = home_selected_;
		if (pressed & BUTTON_LEFT && at != 0 && at != below)
			at--;
		if (pressed & BUTTON_RIGHT && at + 1 != below && at + 1 < tiles.size())
			at++;
		if (pressed & BUTTON_DOWN && at < below)
			at = below + (at > 0);
		else if (pressed & BUTTON_UP && at >= below && below > 0)
			at = std::min(at - below, below - 1);
		if (pressed & BUTTON_A && !tiles[at].game)
			return go_to(tiles[at].goes_to);
	} else {
		Grid &grid = this->grid();
		for (const uint16_t direction : { BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT }) {
			if (pressed & direction)
				grid.selected = grid.placement.step(grid.selected, direction);
		}
	}
	if (const Game *const game = selected_game()) {
		if (pressed & BUTTON_A) {
			play(*game, request);
		} else if (pressed & BUTTON_Y) {
			details_ = game->path;
			details_line_ = 0;
		}
	}
}

std::string Interface::bytes_text(uint64_t bytes) const
{
	const bool large = bytes >= 1'000'000'000, small = bytes < 1'000'000;
	if (small)
		return std::to_string(bytes ? std::max<uint64_t>(1, bytes / 1000) : 0) + " KB";
	const uint64_t tenths = bytes / (large ? 100'000'000 : 100'000);
	std::string text = std::to_string(tenths / 10);
	if (large && tenths < 1000)
		text += texts_.get("decimal_point") + std::to_string(tenths % 10);
	return text + (large ? " GB" : " MB");
}

std::string Interface::size_text(const Game &game) const { return game.size_bytes ? bytes_text(game.size_bytes) : "…"; }

std::string Interface::kind_text(const Game &game) const
{
	if (game.kind == GameKind::Rom)
		return game.system;
	if (game.kind == GameKind::Classic)
		return texts_.get("format_classic");
	return texts_.get(game.kind == GameKind::Folder ? "format_folder" : game.kind == GameKind::Arcade ? "format_arcade" : "format_god");
}

std::string Interface::drive_name(const Drive &drive) const
{
	switch (drive.kind) {
	case Drive::Internal: return texts_.get("files_internal");
	case Drive::HardDrive: return texts_.get("files_hdd");
	case Drive::External: return texts_.get("files_external");
	case Drive::Usb: return texts_.get("files_usb", { std::to_string(drive.number) });
	case Drive::System: break;
	}
	return texts_.get("settings_system");
}

std::string Interface::free_text(const Drive &drive) const 
{
	return drive.unreadable ? texts_.get("drive_unreadable") : texts_.get("files_free", { bytes_text(drive.free_bytes) });
}

std::string Interface::time_text(const Game &game) const
{
	const std::string hours = std::to_string(game.play_minutes / 60), minutes = std::to_string(game.play_minutes % 60);
	return !game.play_minutes ? texts_.get("time_none")
		: game.play_minutes < 60 ? texts_.get("time_minutes", { minutes })
								 : texts_.get("time_hours", { hours, minutes });
}

std::string Interface::date_text(const Game &game, int64_t now) const
{
	if (!game.last_played)
		return texts_.get("time_never");
	const auto local = [](int64_t seconds) {
		const auto time = static_cast<time_t>(seconds);
		tm result = {};
		(void)localtime_r(&time, &result);
		return result;
	};
	const tm then = local(game.last_played), today = local(now), yesterday = local(now - 24 * 60 * 60);
	const auto same = [&](const tm &day) { return then.tm_yday == day.tm_yday && then.tm_year == day.tm_year; };
	if (same(today))
		return texts_.get("time_today");
	if (same(yesterday))
		return texts_.get("time_yesterday");
	const auto two = [](int value) { return std::string(value < 10 ? "0" : "") + std::to_string(value); };
	return texts_.get("date", { two(then.tm_mday), two(then.tm_mon + 1), std::to_string(then.tm_year + 1900) });
}

void Interface::ring(const Box &target, float seconds)
{
	if (!ring_placed_)
		ring_ = target;
	ring_placed_ = true;
	approach(ring_.x, target.x, seconds);
	approach(ring_.y, target.y, seconds);
	approach(ring_.w, target.w, seconds);
	approach(ring_.h, target.h, seconds);
}

void Interface::focus(Canvas &canvas, const Box &box, float corner) const
{
	canvas.outline(box.grown(4), theme_.background_top, corner + 4, 4);
	canvas.outline(box.grown(8), covered() ? EDGE : theme_.accent, corner + 8, 4);
}

void Interface::draw_ring(Canvas &canvas, float across, float down) const
{
	focus(canvas, { ring_.x + across, ring_.y + down, ring_.w, ring_.h }, radius());
}

void Interface::meter(Canvas &canvas, const Box &box, float share, uint32_t color) const
{
	canvas.fill(box, track(), 1, box.h / 2);
	if (share > 0)
		canvas.fill({ box.x, box.y, std::max(box.h, box.w * std::min(share, 1.0f)), box.h }, color, 1, box.h / 2);
}

void Interface::button(Canvas &canvas, const Box &box, const std::string &text, bool on) const
{
	canvas.fill(box, on ? theme_.accent : raised(), 1, small_radius());
	canvas.text(Font::TextSemiBold, 20, box.x + box.w / 2, box.y + box.h / 2, on ? text_color_on(theme_.accent) : INK, text, Align::Center, box.w - 16);
}

// The game's own cover or a drawn one, cut to fit the box. A drawn one says which game it is, unless a name is near.
void Interface::cover(Canvas &canvas, const Box &box, const Game &game, float corner, ImDrawFlags corners, bool name, float strip) const
{
	const std::optional<ImTextureRef> own = own_art(game, Art::Cover);
	const float size = std::clamp(box.w * 0.12f, 13.0f, 24.0f);
	if (!own) {
		// Alike for every game without one, with the icon in the middle of what the name leaves.
		if (name)
			strip = size * 2.2f;
		canvas.fill(box, NO_COVER, 1, corner, corners);
		const float free = box.h - strip, scale = std::min(box.w, free) * 0.34f / 24;
		canvas.path_outline(ICON_NOTHING, { box.x + box.w / 2 - 12 * scale, box.y + free / 2 - 12 * scale, scale, scale }, NO_COVER_ICON, std::clamp(scale * 1.7f, 1.4f, 5.0f));
		if (!name)
			return;
		canvas.fill({ box.x, box.y + free, box.w, strip }, DARK, 0.74f, std::min(corner, strip / 2), ImDrawFlags_RoundCornersBottom);
		canvas.text(Font::TextSemiBold, size, box.x + size * 0.7f, box.y + box.h - strip / 2, INK, game.name, Align::Left, box.w - size * 1.4f);
		return;
	}
	const float shown = std::min(1.0f, box.h / box.w * 3 / 4), top = (1 - shown) * 0.45f;
	const float across = std::min(1.0f, box.w / box.h * 4 / 3), left = (1 - across) / 2;
	canvas.image(box, *own, corner, corners, { left, top }, { left + across, top + shown });
}

void Interface::draw(const Status &status, float width, float seconds)
{
	Canvas canvas(width);
	art_ = status.art;
	follow_mapping(status, seconds);
	canvas.gradient({ 0, 0, 1280, 720 }, theme_.background_top, theme_.background_bottom);
	const Game *const details = find(details_);
	const int mark = canvas.mark();
	if (details) {
		draw_details(canvas, *details, status);
	} else {
		switch (tab_) {
		case Home: draw_home(canvas, status, seconds); break;
		case Files: draw_files(canvas, seconds); break;
		case Downloads: draw_downloads(canvas, seconds); break;
		case Plugins: draw_plugins(canvas, seconds); break;
		case Setup: draw_setup(canvas, status); break;
		case Search: draw_search(canvas); break;
		default: draw_grid(canvas, grid(), status, seconds); break;
		}
	}
	enter_screen(canvas, mark, seconds);
	draw_bar(canvas, status);
	// The menu would cover the hints.
	const bool menu = sheet_.open && sheet_.shows_status && !dialog_;
	if (!menu)
		draw_hints(canvas, status);
	draw_panel(canvas, seconds);
	draw_sheet(canvas, status, seconds);
	if (menu)
		draw_hints(canvas, status);
	if (picker_)
		draw_picker(canvas);
	if (name_)
		draw_name(canvas);
	if (dialog_)
		draw_dialog(canvas);
	draw_message(canvas, seconds);
}

// The new screen comes in over the background, and the bar and the hints stay.
void Interface::enter_screen(Canvas &canvas, int mark, float seconds)
{
	constexpr float LASTS[] = { 0.12f, 0.2f, 0.34f }, SLIDE = 70, START_SIZE = 0.95f;
	enum { AT_ONCE, FADE, GROW = 3 };
	if (tab_ != drawn_tab_ || details_ != drawn_details_) {
		// Round the end, the search is beside the start.
		const bool next = tab_ != drawn_tab_ ? (tab_ - drawn_tab_ + TAB_COUNT) % TAB_COUNT <= TAB_COUNT / 2 : !details_.empty();
		entering_side_ = next ? 1.0f : -1.0f;
		entering_ = 0;
		drawn_tab_ = tab_;
		drawn_details_ = details_;
	}
	const float lasts = LASTS[theme_.transition_speed];
	if (theme_.transition == AT_ONCE || entering_ >= lasts)
		return;
	entering_ += std::min(seconds, 1.0f / 30);
	const float left = 1 - std::min(entering_ / lasts, 1.0f), still = left * left * left;
	canvas.enter(mark, 1 - still, theme_.transition == FADE || theme_.transition == GROW ? 0 : SLIDE * still * entering_side_,
		theme_.transition == GROW ? 1 - (1 - START_SIZE) * still : 1);
}

void Interface::draw_bar(Canvas &canvas, const Status &status) const
{
	constexpr float MIDDLE = 60, SIZE = 21, SIZE_HERE = 28, GAP_MAX = 42;
	const auto key = [&](float x, const char *name) {
		const float width = Canvas::text_width(Font::TextSemiBold, 16, name) + 20;
		canvas.outline({ x, MIDDLE - 14, width, 28 }, KEY_EDGE, 8, 2);
		canvas.text(Font::TextSemiBold, 16, x + 10, MIDDLE, DIM, name);
		return width;
	};
	float x = LEFT;
	x += key(x, "LB") + 30;
	// The names share the room there is up to the clock, whatever the language.
	const float end = RIGHT - (status.has_avatar ? 80 : 0) - Canvas::text_width(Font::DisplayBold, 24, status.clock) - 40;
	float names = 0;
	for (int i = 0; i < Search; i++)
		names += Canvas::text_width(i == tab_ ? Font::DisplayExtraBold : Font::Text, i == tab_ ? SIZE_HERE : SIZE, texts_.get(TAB_NAMES[i]));
	const float search = tab_ == Search ? 32 : 24, key_width = Canvas::text_width(Font::TextSemiBold, 16, "RB") + 20;
	const float gap = std::min((end - x - names - search - key_width) / (Search + 1), GAP_MAX);
	for (int i = 0; i < Search; i++) {
		const bool here = i == tab_;
		x += canvas.text(here ? Font::DisplayExtraBold : Font::Text, here ? SIZE_HERE : SIZE, x, MIDDLE, here ? INK : TAB_DIM, texts_.get(TAB_NAMES[i])) + gap;
	}
	const bool here = tab_ == Search;
	const float size = search, reach = size * 0.29f, middle = x + size * 0.44f;
	const uint32_t color = here ? INK : TAB_DIM;
	canvas.ring(middle, MIDDLE - size * 0.06f, reach, color, here ? 4.2f : 2.4f);
	canvas.line({ { middle + reach * 0.75f, MIDDLE - size * 0.06f + reach * 0.75f }, { middle + size * 0.42f, MIDDLE + size * 0.36f } }, color,
		here ? 4.2f : 2.4f);
	key(x + size + gap, "RB");

	float right = RIGHT;
	if (status.has_avatar) {
		canvas.circle(right - 32, MIDDLE, 32, raised());
		canvas.image({ right - 64, MIDDLE - 32, 64, 64 }, status.avatar, 32);
		right -= 80;
	}
	canvas.text(Font::DisplayBold, 24, right, MIDDLE, INK, status.clock, Align::Right);
}

void Interface::draw_hints(Canvas &canvas, const Status &status) const
{
	constexpr float MIDDLE = 672;
	constexpr uint32_t GREEN = 0x5FD17C, RED = 0xF0776A, BLUE = 0x6DB3FF, YELLOW = 0xF2CF4A, GRAY = 0xC3CBC7;
	float x = LEFT;
	const auto hint = [&](const char *button, uint32_t color, const char *text) {
		const bool letter = !button[1];
		const float size = letter ? 17 : 14, width = letter ? 28 : Canvas::text_width(Font::DisplayExtraBold, size, button) + 20;
		canvas.fill({ x, MIDDLE - 14, width, 28 }, color, 1, 14);
		canvas.text(Font::DisplayExtraBold, size, x + width / 2, MIDDLE, 0x0D100F, button, Align::Center);
		x += width + 10;
		x += canvas.text(Font::Text, 18, x, MIDDLE, HINT, texts_.get(text)) + 30;
	};
	if (testing()) {
		hint("B", RED, "action_back");
		return;
	}
	if (dialog_) {
		hint("A", GREEN, "action_choose");
		hint("B", RED, "action_cancel");
		return;
	}
	if (name_) {
		hint("A", GREEN, "search_type");
		hint("X", BLUE, "search_erase");
		if (name_->address)
			hint("Y", YELLOW, name_->keyboard.symbols ? "keys_letters" : "keys_symbols");
		hint("START", GRAY, "action_done");
		hint("B", RED, "action_cancel");
		return;
	}
	if (sheet_.open) {
		hint("A", GREEN, "action_choose");
		hint("B", RED, "options_close");
		return;
	}
	if (picker_) {
		hint("LB RB", GRAY, "picker_hue");
		hint("A", GREEN, "picker_use");
		hint("B", RED, "action_cancel");
		return;
	}
	if (panel_open_) {
		hint("LB RB", GRAY, "options_change");
		hint("Y", YELLOW, "options_reset");
		hint("B", RED, "options_close");
		return;
	}
	if (find(details_)) {
		hint("A", GREEN, "action_choose");
		hint("B", RED, "action_back");
		return;
	}
	const Game *const game = tab_ <= Apps ? selected_game() : nullptr;
	switch (tab_) {
	case Home:
	case Games:
	case Apps:
		if (game)
			hint("A", GREEN, tab_ == Apps ? "action_open" : "action_play");
		else if (tab_ == Home)
			hint("A", GREEN, "action_open");
		if (game)
			hint("Y", YELLOW, "action_details");
		break;
	case Files:
		if (settings_.files_by_folder) {
			hint("A", GREEN, "action_open");
			hint("X", BLUE, "action_copy");
			hint("Y", YELLOW, "action_more");
		} else if (const Drive *const drive = place(); drive && !drive->unreadable) {
			const bool usb = drive->kind == Drive::Usb || drive->kind == Drive::External;
			if (!in_place_)
				hint("A", GREEN, "action_open");
			else if (usb)
				hint("A", GREEN, "action_mark");
			else if (drive->kind == Drive::HardDrive)
				hint("A", GREEN, "action_details");
			if (usb)
				hint("X", BLUE, "action_copy");
		}
		break;
	case Downloads:
		if (!download_rows_.empty())
			hint("A", GREEN, "action_choose");
		hint("X", BLUE, "server_add");
		break;
	case Plugins:
		if (!plugins_.empty())
			hint("A", GREEN, plugins_[plugin_].installed ? "action_choose" : "plugin_install");
		if (!plugins_.empty())
			hint("Y", YELLOW, "action_details");
		hint("X", BLUE, "plugins_look");
		break;
	case Setup:
		if (mapping_)
			break;
		if (section_ == Network && inside_)
			hint("A", GREEN, network_line_ == 2 ? "assistants_change" : network_line_ ? "ftp_change" : settings_.ftp ? "ftp_turn_off" : "ftp_turn_on");
		else if (section_ == Look || section_ == Tongue || section_ == General || section_ == Network)
			hint("A", GREEN, "action_choose");
		else if (section_ == Controllers && !status.pads.empty())
			hint("A", GREEN, "pad_test");
		if (section_ == Controllers && !inside_ && can_map())
			hint("Y", YELLOW, "pad_map");
		if (section_ == System && update_.state == UpdateStatus::Available)
			hint("A", GREEN, "update_now");
		else if (section_ == System && (update_.state <= UpdateStatus::Current || update_.state == UpdateStatus::Failed) && update_.state != UpdateStatus::Checking)
			hint("A", GREEN, "update_look");
		if (section_ == System)
			hint("X", BLUE, status.bad_memory ? "system_check_again" : "system_check");
		break;
	default:
		hint("A", GREEN, in_results_ ? "action_open" : "search_type");
		if (!in_results_)
			hint("X", BLUE, "search_erase");
		else if (result_ < results_.size() && entries_[results_[result_]].kind <= Result::AnApp)
			hint("Y", YELLOW, "action_details");
		break;
	}
	if (tab_ != Home)
		hint("B", RED, "action_back");
	if (tab_ <= Files)
		hint("START", GRAY, "options");
	if (!mapping_)
		hint("BACK", GRAY, "menu");
	// A copy goes on whatever the screen.
	if (progress_ && !progress_->finished && progress_->total && tab_ != Files && RIGHT - x > 200) {
		const float share = static_cast<float>(progress_->done) / static_cast<float>(progress_->total);
		canvas.text(Font::Text, 16, RIGHT - 130, MIDDLE, DIM, texts_.get("files_copying_short"), Align::Right, RIGHT - x - 130);
		meter(canvas, { RIGHT - 118, MIDDLE - 4, 118, 8 }, share, theme_.accent);
		return;
	}
	const auto running = std::find_if(downloads_.begin(), downloads_.end(), [](const Download &one) { return one.state == Download::Running; });
	if (running != downloads_.end() && running->total && tab_ != Downloads && RIGHT - x > 200) {
		const auto share = static_cast<float>(static_cast<double>(running->done) / static_cast<double>(running->total));
		canvas.text(Font::Text, 16, RIGHT - 130, MIDDLE, DIM, texts_.get("download_short"), Align::Right, RIGHT - x - 130);
		meter(canvas, { RIGHT - 118, MIDDLE - 4, 118, 8 }, share, theme_.accent);
		return;
	}
	// The console's memory, while there's nothing else to follow.
	if (!status.memory_total || RIGHT - x < 220)
		return;
	constexpr float NEARLY_FULL = 0.9f;
	const float share = static_cast<float>(status.memory_used) / static_cast<float>(status.memory_total);
	const float words = canvas.text(Font::Text, 16, RIGHT, MIDDLE, DIM,
		texts_.get("memory_used", { std::to_string(status.memory_used >> 20), std::to_string(status.memory_total >> 20) }), Align::Right);
	meter(canvas, { RIGHT - words - 76, MIDDLE - 3, 64, 6 }, share, share > NEARLY_FULL ? WARM : DIM);
}

void Interface::draw_home(Canvas &canvas, const Status &, float seconds)
{
	const std::vector<Tile> tiles = home_tiles();
	const Drive *const drive = hard_drive();
	for (size_t i = 0; i < tiles.size(); i++) {
		const auto &[box, game, goes_to] = tiles[i];
		canvas.shadow(box, radius(), theme_.shadow);
		if (!game) {
			canvas.fill(box, theme_.surface, 1, radius());
			const bool apps = goes_to == Apps;
			canvas.text(Font::DisplayBold, 26, box.x + 24, box.y + 40, INK, texts_.get(apps ? "tab_apps" : "home_all_games"));
			const size_t count = (apps ? apps_ : games_).games.size();
			canvas.text(Font::Text, 20, box.x + 24, box.y + 72, DIM, texts_.get("home_installed", { std::to_string(count) }));
			if (!apps && drive)
				canvas.text(Font::Text, 20, box.x + box.w - 24, box.y + 72, DIM, drive_name(*drive) + ": " + free_text(*drive), Align::Right);
			continue;
		}
		const bool large = i == 0;
		const float strip = large ? 92 : 62;
		if (const auto wide = box.w > box.h ? own_art(*game, Art::Wide) : std::nullopt) {
			const float shape = box.w / box.h * 9 / 16, across = std::min(1.0f, shape), down = std::min(1.0f, 1 / shape);
			canvas.image(box, *wide, radius(), 0, { (1 - across) / 2, (1 - down) / 3 }, { (1 + across) / 2, (1 - down) / 3 + down });
		} else {
			cover(canvas, box, *game, radius(), 0, false, strip);
		}
		canvas.fill({ box.x, box.y + box.h - strip, box.w, strip }, DARK, 0.74f, radius(), ImDrawFlags_RoundCornersBottom);
		const float middle = box.y + box.h - strip / 2;
		if (large) {
			const std::string action = texts_.get(game->last_played ? "action_continue" : "action_play");
			const float width = Canvas::text_width(Font::DisplayBold, 20, action) + 48;
			const Box place = { box.x + box.w - 26 - width, middle - 24, width, 48 };
			canvas.fill(place, theme_.accent, 1, radius() * 0.7f);
			canvas.text(Font::DisplayBold, 20, place.x + width / 2, middle, text_color_on(theme_.accent), action, Align::Center);
			canvas.text(Font::DisplayExtraBold, 34, box.x + 26, middle, INK, game->name, Align::Left, place.x - box.x - 50);
		} else {
			canvas.text(Font::DisplayBold, 22, box.x + 20, middle, INK, game->name, Align::Left, box.w - 40);
		}
	}
	ring(tiles[home_selected_].box, seconds);
	draw_ring(canvas, 0, 0);
}

void Interface::draw_facts(Canvas &canvas, const Game &game, const Status &status, float x, float y, float column, float size) const
{
	const std::pair<const char *, std::string> FACTS[] = { { "game_space", size_text(game) }, { "game_format", kind_text(game) },
		{ "game_play_time", time_text(game) }, { "game_last_time", date_text(game, status.now) } };
	for (size_t i = 0; i < std::size(FACTS); i++) {
		const float left = x + static_cast<float>(i % 2) * column, top = y + static_cast<float>(i / 2) * (size + 48);
		canvas.text(Font::Text, 18, left, top, DIM, texts_.get(FACTS[i].first));
		canvas.text(Font::DisplayBold, size, left, top + 16 + size / 2, INK, FACTS[i].second, Align::Left, column - 16);
	}
}

void Interface::draw_details(Canvas &canvas, const Game &game, const Status &status)
{
	constexpr Box COVER = { LEFT, 116, 378, 504 };
	constexpr float X = LEFT + 378 + 48;
	canvas.shadow(COVER, radius(), theme_.shadow);
	cover(canvas, COVER, game, radius(), 0, false);
	canvas.text(Font::DisplayExtraBold, 52, X, 146, INK, game.name, Align::Left, RIGHT - X);
	draw_facts(canvas, game, status, X, 206, 312, 32);
	const std::string lines[] = { texts_.get(game.favorite ? "game_unfavorite" : "game_favorite"), texts_.get("game_cover"), texts_.get("game_delete") };
	for (size_t i = 0; i < std::size(lines); i++) {
		const Box row = { X, 442 + static_cast<float>(i) * 62, 460, 54 };
		const bool here = i == details_line_;
		canvas.fill(row, here ? covered() ? raised() : theme_.accent : theme_.surface, 1, small_radius());
		canvas.text(here ? Font::TextSemiBold : Font::Text, 20, row.x + 22, row.y + row.h / 2,
			here && !covered() ? text_color_on(theme_.accent) : i == 2 ? WARM : INK, lines[i]);
	}
}

// Where a panel slides in from the right, with a shade before it.
void Interface::draw_side(Canvas &canvas, float shown, bool left) const
{
	const Box box = left ? Box{ LEFT_PANEL * (shown - 1), 0, LEFT_PANEL, 720 } : Box{ 1280 - PANEL * shown, 0, PANEL, 720 };
	for (int i = 1; i <= 6; i++) {
		const float width = static_cast<float>(i) * 7;
		canvas.fill({ left ? box.x + box.w : box.x - width, 0, width, 720 }, 0x000000, 0.09f);
	}
	canvas.fill(box, theme_.background_bottom);
}

void Interface::draw_panel(Canvas &canvas, float seconds)
{
	approach(panel_shown_, panel_open_ ? 1 : 0, seconds, 0.004f);
	if (panel_shown_ <= 0)
		return;
	const std::vector<Option> lines = options(tab_);
	if (lines.empty())
		return;
	draw_side(canvas, panel_shown_);
	const float x = 1280 - PANEL * panel_shown_ + 32;
	canvas.text(Font::DisplayExtraBold, 30, x, 54, INK, texts_.get("options_title", { texts_.get(TAB_NAMES[tab_]) }), Align::Left, PANEL - 64);
	for (size_t i = 0; i < lines.size(); i++) {
		const Option &line = lines[i];
		const Box row = { x, 102 + static_cast<float>(i) * 96, PANEL - 64, 84 };
		const bool here = i == panel_line_;
		canvas.fill(row, theme_.surface, 1, radius());
		if (here) {
			canvas.outline(row.grown(4), theme_.background_bottom, radius() + 4, 4);
			canvas.outline(row.grown(8), theme_.accent, radius() + 8, 4);
		}
		canvas.text(Font::Text, 17, row.x + 20, row.y + 21, DIM, texts_.get(line.name));
		canvas.text(Font::DisplayBold, 24, row.x + 20, row.y + 46, INK, texts_.get(line.values[static_cast<size_t>(line.value)]), Align::Left,
			here ? 186 : 300);
		for (size_t v = 0; v < line.values.size(); v++)
			canvas.fill({ row.x + 20 + static_cast<float>(v) * 23, row.y + 67, 18, 4 }, static_cast<int>(v) == line.value ? theme_.accent : track(), 1, 2);
		for (int side = 0; here && side < 2; side++) {
			const Box key = { row.x + row.w - 110 + static_cast<float>(side) * 50, row.y + 22, 44, 40 };
			canvas.outline(key, EDGE, 10, 2);
			canvas.text(Font::TextSemiBold, 17, key.x + key.w / 2, key.y + key.h / 2, INK, side ? "RB" : "LB", Align::Center);
		}
	}
}

void Interface::draw_sheet(Canvas &canvas, const Status &status, float seconds)
{
	approach(sheet_.shown, sheet_.open ? 1 : 0, seconds, 0.004f);
	if (sheet_.shown <= 0)
		return;
	// The menu comes from the left, over the hints' side, and what's about the screen itself from the right.
	const bool left = sheet_.shows_status;
	draw_side(canvas, sheet_.shown, left);
	const float x = left ? LEFT_PANEL * (sheet_.shown - 1) + MARGIN : 1280 - PANEL * sheet_.shown + 32, width = PANEL - 64;
	float y = 102;
	if (sheet_.shows_status) {
		const float name = status.has_avatar ? x + 92 : x;
		if (status.has_avatar) {
			canvas.circle(x + 38, 70, 38, raised());
			canvas.image({ x, 32, 76, 76 }, status.avatar, 38);
		}
		canvas.text(Font::DisplayExtraBold, 28, name, 58, INK, status.profile.empty() ? texts_.get("menu_no_profile") : status.profile, Align::Left,
			x + width - name);
		canvas.text(Font::Text, 18, name, 90, DIM, status.clock);
		y = 140;
	} else {
		canvas.text(Font::DisplayExtraBold, 30, x, 54, INK, sheet_.title, Align::Left, width);
	}
	if (!sheet_.note.empty()) {
		y = 92 + 22 * static_cast<float>(canvas.paragraph(Font::Text, 16, x, 92, DIM, sheet_.facts, width, 3));
		y += 16 + 26 * static_cast<float>(canvas.paragraph(Font::Text, 19, x, y + 16, INK, sheet_.note, width, 5));
		if (!sheet_.steps.empty())
			canvas.text(Font::DisplayBold, 22, x, y + 34, INK, texts_.get("plugin_how_to_use"));
		y += 64;
		for (size_t i = 0; i < sheet_.steps.size(); i++) {
			canvas.text(Font::TextSemiBold, 18, x, y, theme_.accent, std::to_string(i + 1));
			y += 10 + 24.3f * static_cast<float>(canvas.paragraph(Font::Text, 18, x + 24, y, DIM, sheet_.steps[i], width - 24, 4));
		}
		y = 720 - 32 - 68 * static_cast<float>(sheet_.items.size());
	}
	// A long list moves so that what's selected stays in sight.
	constexpr size_t ROWS = 8;
	const size_t first = sheet_.selected < ROWS ? 0 : sheet_.selected - ROWS + 1;
	for (size_t i = first; i < std::min(sheet_.items.size(), first + ROWS); i++) {
		const SheetItem &item = sheet_.items[i];
		const Box row = { x, y, width, 58 };
		const bool here = i == sheet_.selected && sheet_.open;
		canvas.fill(row, here ? theme_.accent : theme_.surface, 1, small_radius());
		canvas.text(Font::TextSemiBold, 21, row.x + 22, row.y + row.h / 2, here ? text_color_on(theme_.accent) : item.warns ? WARM : INK, item.text,
			Align::Left, width - 44);
		y += 68;
	}
	if (!sheet_.shows_status)
		return;
	const auto fact = [&](float left, float top, const char *key, const std::string &value) {
		canvas.text(Font::Text, 17, left, top, DIM, texts_.get(key));
		canvas.text(Font::DisplayBold, 26, left, top + 28, INK, value);
	};
	if (status.heat) {
		fact(x, 516, "system_cpu", degrees(status.heat->cpu));
		fact(x + 120, 516, "system_gpu", degrees(status.heat->gpu));
		fact(x + 230, 516, "system_memory", degrees(status.heat->memory));
	}
	fact(x, 582, "settings_controllers", std::to_string(status.pads.size()));
}

void Interface::draw_dialog(Canvas &canvas) const
{
	canvas.fill({ 0, 0, 1280, 640 }, 0x000000, 0.62f);
	constexpr Box BOX = { 300, 230, 680, 250 };
	canvas.shadow(BOX, radius(), 100);
	canvas.fill(BOX, theme_.surface, 1, radius());
	canvas.text(Font::DisplayExtraBold, 30, BOX.x + 36, BOX.y + 48, INK, dialog_->title, Align::Left, BOX.w - 72);
	canvas.paragraph(Font::Text, 20, BOX.x + 36, BOX.y + 92, DIM, dialog_->text, BOX.w - 72, 2);
	button(canvas, { BOX.x + 36, BOX.y + 168, 296, 54 }, texts_.get("action_cancel"), !dialog_->on_yes);
	button(canvas, { BOX.x + 348, BOX.y + 168, 296, 54 }, dialog_->yes, dialog_->on_yes);
}

void Interface::draw_name(Canvas &canvas) const
{
	canvas.fill({ 0, 0, 1280, 640 }, 0x000000, 0.62f);
	constexpr Box BOX = { 412, 40, 456, 596 };
	canvas.shadow(BOX, radius(), 100);
	canvas.fill(BOX, theme_.background_bottom, 1, radius());
	canvas.text(Font::DisplayBold, 24, BOX.x + 32, BOX.y + 34, INK, name_->title, Align::Left, BOX.w - 64);
	const Box field = { BOX.x + 32, BOX.y + 62, 392, 62 };
	canvas.fill(field, theme_.surface, 1, radius());
	const float width = canvas.text(Font::DisplayBold, 24, field.x + 20, field.y + 31, INK, name_->text, Align::Left, field.w - 48);
	canvas.fill({ field.x + 24 + width, field.y + 14, 3, 34 }, theme_.accent);
	draw_keys(canvas, BOX.x + 32, BOX.y + 142, name_->keyboard, true, {});
}

void Interface::draw_message(Canvas &canvas, float seconds)
{
	if (message_left_ <= 0)
		return;
	message_left_ -= seconds;
	const float shown = std::min(1.0f, message_left_ * 4), width = std::min(900.0f, Canvas::text_width(Font::TextSemiBold, 20, message_) + 56);
	const Box box = { 640 - width / 2, 580 + (1 - shown) * 12, width, 52 };
	canvas.fill(box, 0xF3F5F4, shown, 26);
	canvas.text(Font::TextSemiBold, 20, 640, box.y + 26, 0x0D100F, message_, Align::Center, width - 40);
}

// A game as a line of the list.
void Interface::draw_row(Canvas &canvas, const Box &box, const Game &game, bool selected, const Status &status) const
{
	const float middle = box.y + box.h / 2, art = box.h - 10;
	const uint32_t ink = selected && !covered() ? text_color_on(theme_.accent) : INK;
	if (selected)
		canvas.fill(box, covered() ? raised() : theme_.accent, 1, small_radius());
	cover(canvas, { box.x + 8, box.y + 5, art * 0.75f, art }, game, 6, 0, false);
	const float name = box.x + 22 + art * 0.75f;
	canvas.text(Font::TextSemiBold, 20, name, middle, ink, game.name, Align::Left, box.x + 408 - name);
	if (game.favorite) {
		canvas.circle(box.x + 426, middle, 12, 0x161B19);
		canvas.star(box.x + 426, middle, 8, STAR);
	}
	canvas.text(Font::Text, 18, box.x + 450, middle, ink, kind_text(game), Align::Left, 60);
	const auto column = [&](SortOrder order, float right, const std::string &text) {
		canvas.text(settings_.sort == order ? Font::TextSemiBold : Font::Text, 18, box.x + right, middle, ink, text, Align::Right);
	};
	column(SortOrder::PlayTime, 640, game.play_minutes ? time_text(game) : "");
	column(SortOrder::LastPlayed, 758, game.last_played ? date_text(game, status.now) : "");
	column(SortOrder::Size, 852, game.size_bytes ? size_text(game) : "");
}

// Its first letter on a color of its own, unless it has a picture.
void Interface::draw_apps(Canvas &canvas, float seconds)
{
	const Placement &placement = apps_.placement;
	const bool placed = ring_placed_, rows = settings_.apps_list;
	ring(placement.boxes[apps_.selected], seconds);
	const float target = placement.scroll(apps_.selected);
	if (!placed)
		apps_.scroll = target;
	approach(apps_.scroll, target, seconds);
	const float down = placement.view.y - apps_.scroll;
	canvas.clip({ 0, 94, 1280, 546 });
	for (size_t i = 0; i < apps_.games.size(); i++) {
		constexpr uint32_t COLORS[] = { 0xFFB27A, 0xB7A6FF, 0x7FD6C2, 0xF2CF4A, 0x8FC4FF, 0xFF9DB8 };
		const Game &app = apps_.games[i];
		Box box = placement.boxes[i];
		box.x += placement.view.x;
		box.y += down;
		if (box.y > 640 || box.y + box.h < 94)
			continue;
		canvas.shadow(box, radius(), theme_.shadow);
		canvas.fill(box, theme_.surface, 1, radius());
		const float size = rows ? 60 : 76, inset = rows ? 16 : 26;
		const Box icon = { box.x + (rows ? 20 : 26), box.y + inset, size, size };
		const std::optional<ImTextureRef> own = own_art(app, Art::Cover);
		if (own) {
			// The middle of the cover, where its picture is.
			canvas.image(icon, *own, small_radius() * 1.4f, 0, { 0.1f, 0.2f }, { 0.9f, 0.8f });
		} else {
			size_t letter = 1;
			while (letter < app.name.size() && (static_cast<unsigned char>(app.name[letter]) & 0xC0) == 0x80)
				letter++;
			canvas.fill(icon, COLORS[art_seed(app) % std::size(COLORS)], 1, small_radius() * 1.4f);
			canvas.text(Font::DisplayExtraBold, size * 0.46f, icon.x + size / 2, icon.y + size / 2, 0x0D100F, app.name.substr(0, letter), Align::Center);
		}
		const std::string kind = texts_.get(fold_text(app.path).contains("/emulators/") ? "app_emulator" : "app_program");
		if (rows) {
			canvas.text(Font::DisplayBold, 25, icon.x + size + 20, box.y + 34, INK, app.name, Align::Left, box.w - 400);
			canvas.text(Font::Text, 18, icon.x + size + 20, box.y + 62, DIM, kind);
			canvas.text(Font::Text, 18, box.x + box.w - 24, box.y + box.h / 2, DIM, app.size_bytes ? size_text(app) : "", Align::Right);
		} else {
			canvas.text(Font::DisplayBold, 28, box.x + 26, box.y + box.h - 68, INK, app.name, Align::Left, box.w - 52);
			canvas.text(Font::Text, 19, box.x + 26, box.y + box.h - 38, DIM, kind);
		}
	}
	draw_ring(canvas, placement.view.x, down);
	canvas.unclip();
}

void Interface::draw_grid(Canvas &canvas, Grid &grid, const Status &status, float seconds)
{
	if (grid.games.empty()) {
		canvas.text(Font::DisplayBold, 30, 640, 330, INK, texts_.get(tab_ == Apps ? "apps_empty" : "games_empty"), Align::Center);
		canvas.text(Font::Text, 20, 640, 376, DIM, texts_.get(tab_ == Apps ? "apps_empty_note" : "games_empty_note"), Align::Center);
		return;
	}
	if (tab_ == Apps)
		return draw_apps(canvas, seconds);
	const Layout layout = settings_.layout;
	const Placement &placement = grid.placement;
	const Game &chosen = grid.games[grid.selected];
	const bool placed = ring_placed_;
	ring(placement.boxes[grid.selected], seconds);
	const float target = placement.scroll(grid.selected);
	if (!placed)
		grid.scroll = target;
	approach(grid.scroll, target, seconds);
	const float across = placement.view.x - (placement.sideways ? grid.scroll : 0);
	const float down = placement.view.y - (placement.sideways ? 0 : grid.scroll);

	if (layout == Layout::Showcase) {
		const std::optional<ImTextureRef> wide = own_art(chosen, Art::Wide), own = own_art(chosen, Art::Cover);
		if (wide)
			canvas.image({ 0, 0, 1280, 720 }, *wide, 0, 0, { 0, 0 }, { 1, 1 }, 0.3f);
		else if (own)
			canvas.image({ 0, 0, 1280, 720 }, *own, 0, 0, { 0, 0.3f }, { 1, 0.72f }, 0.2f);
		constexpr Box COVER = { LEFT, 108, 252, 336 };
		canvas.shadow(COVER, radius(), theme_.shadow);
		cover(canvas, COVER, chosen, radius(), 0, false);
		canvas.text(Font::DisplayExtraBold, 52, 360, 196, INK, chosen.name, Align::Left, RIGHT - 360);
		draw_facts(canvas, chosen, status, 360, 258, 248, 26);
	}
	if (layout == Layout::List) {
		constexpr Box COVER = { 968, 104, 248, 331 };
		canvas.shadow(COVER, radius(), theme_.shadow);
		cover(canvas, COVER, chosen, radius(), 0, false);
	}

	// The list ends at its last row; the others leave room for the ring and the shadows.
	const Box shown = layout == Layout::List ? placement.view : Box{ 0, 94, 1280, 546 };
	canvas.clip(shown);
	for (const Placement::Heading &heading : placement.headings) {
		const float x = heading.x + across, y = heading.y + down + 20;
		const Game &first = grid.games[heading.first];
		if (y < shown.y - 20 || y > shown.y + shown.h + 20 || x > 1280)
			continue;
		const float width = canvas.text(Font::DisplayBold, 24, x, y, INK, first.kind == GameKind::Rom ? first.system : texts_.get(first.kind == GameKind::Classic ? "platform_classic" : "platform_360"));
		canvas.text(Font::Text, 18, x + width + 12, y + 1, DIM, std::to_string(heading.count));
	}
	for (size_t i = 0; i < grid.games.size(); i++) {
		const Game &game = grid.games[i];
		Box box = placement.boxes[i];
		box.x += across;
		box.y += down;
		// Only what's in sight, however many games there are.
		if (box.y > shown.y + shown.h || box.y + box.h < shown.y || box.x > 1280 || box.x + box.w < 0)
			continue;
		if (layout == Layout::List) {
			draw_row(canvas, box, game, i == grid.selected, status);
			continue;
		}
		canvas.shadow(box, radius(), theme_.shadow);
		const bool label = placement.label > 0;
		if (layout == Layout::Mosaic) {
			cover(canvas, box, game, radius(), 0, !label);
			if (label)
				canvas.fill({ box.x, box.y + box.h - placement.label, box.w, placement.label }, DARK, 0.74f, std::min(radius(), placement.label / 2),
					ImDrawFlags_RoundCornersBottom);
		} else {
			if (label)
				canvas.fill(box, theme_.surface, 1, radius());
			cover(canvas, { box.x, box.y, box.w, box.h - placement.label }, game, radius(), label ? ImDrawFlags_RoundCornersTop : 0, !label);
		}
		if (label)
			canvas.text(Font::TextSemiBold, 18, box.x + 12, box.y + box.h - placement.label / 2, INK, game.name, Align::Left, box.w - 24);
		if (game.favorite) {
			canvas.circle(box.x + box.w - 22, box.y + 22, 14, 0x0C0F0E, 0.78f);
			canvas.star(box.x + box.w - 22, box.y + 22, 9, STAR);
		}
	}
	if (layout != Layout::List)
		draw_ring(canvas, across, down);
	canvas.unclip();
}

} // namespace x360
