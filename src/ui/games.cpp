// SPDX-License-Identifier: GPL-3.0-or-later
// The home screen, the games, the apps and the details of one.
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
constexpr float SEARCH_BAR = 46, SEARCH_WIDTH = 440, TOP_BAR = 104, UNDER_BAR = 28;
constexpr size_t BAR = SIZE_MAX; // instead of a game's place

constexpr uint32_t NO_COVER = 0x3A3F40, NO_COVER_ICON = 0x868D8E;

uint32_t art_seed(const Game &game)
{
	uint32_t seed = game.title_id;
	for (const char c : game.name)
		seed = seed * 31 + static_cast<unsigned char>(c);
	return seed;
}

void move(size_t &selected, const Placement &placement, uint16_t pressed)
{
	for (const uint16_t direction : { BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT }) {
		if (pressed & direction)
			selected = placement.step(selected, direction);
	}
}

} // namespace

const Game *Interface::selected_game() const
{
	if (tab_ == Home)
		return home_selected_ < recent_.size() ? &recent_[home_selected_] : nullptr;
	const Grid &grid = tab_ == Apps ? apps_ : games_;
	return in_bar_ || grid.selected >= grid.shown.size() ? nullptr : grid.shown[grid.selected];
}

std::string Interface::selected_path() const { return games_.selected < games_.shown.size() ? games_.shown[games_.selected]->path : ""; }

const Game *Interface::shown_game(const std::string &path) const
{
	const auto among = [&](const std::vector<Game> &games) {
		const auto found = std::find_if(games.begin(), games.end(), [&](const Game &game) { return game.path == path; });
		return found == games.end() ? nullptr : &*found;
	};
	if (const Game *const game = among(coming_))
		return game;
	if (const Game *const game = among(games_.games))
		return game;
	Game wanted;
	wanted.path = path;
	wanted.server = 1;
	const auto at = path.starts_with("server:/") ? shelf_->find(server_id(wanted)) : std::nullopt;
	return at ? &shelf_->games[*at] : nullptr;
}

// Puts the games in order and in place, with the one at this path selected if it's among them.
void Interface::arrange(Grid &grid, const std::string &selected)
{
	const bool games = &grid == &games_;
	if (games)
		sort_games(grid.games, settings_.sort, settings_.reversed, settings_.favorites_first);
	else
		sort_games(grid.games, settings_.apps_sort, false, false);
	if (games) {
		list_games();
	} else {
		grid.shown.clear();
		for (const Game &game : grid.games)
			grid.shown.push_back(&game);
	}
	const std::vector<size_t> groups = games && settings_.by_platform ? group_by_platform(grid.shown) : std::vector<size_t>();
	const size_t count = grid.shown.size();
	const auto same = std::find_if(grid.shown.begin(), grid.shown.end(), [one = games ? shown_game(selected) : find(selected)](const Game *game) { return game == one; });
	if (same != grid.shown.end())
		grid.selected = static_cast<size_t>(same - grid.shown.begin());
	grid.selected = std::min(grid.selected, count ? count - 1 : 0);
	grid.placement = !groups.empty() ? place_groups(settings_.layout, settings_.size, groups, settings_.show_names)
		: games ? place_games(settings_.layout, settings_.size, count, settings_.show_names)
						   : place_apps(settings_.apps_list, count);
	if (games && settings_.layout != Layout::Showcase)
		grid.placement.put_head(SEARCH_BAR + UNDER_BAR);
}

// After a change to the options: the games keep their selection.
void Interface::arrange_all()
{
	for (Grid *const grid : { &games_, &apps_ })
		arrange(*grid, grid->selected < grid->shown.size() ? grid->shown[grid->selected]->path : "");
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

void Interface::update_games(uint16_t pressed, Request &request)
{
	if (pressed & BUTTON_B && tab_ != Home)
		return go_to(Home);
	if (tab_ == Home) {
		const std::vector<Tile> tiles = home_tiles();
		Placement placement;
		for (const Tile &tile : tiles)
			placement.boxes.push_back(tile.box);
		move(home_selected_, placement, pressed);
		if (const Tile &tile = tiles[home_selected_]; pressed & BUTTON_A && !tile.game)
			return go_to(tile.goes_to);
	} else {
		if (tab_ == Games && move_to_bar(pressed))
			return;
		Grid &grid = this->grid();
		move(grid.selected, grid.placement, pressed);
	}
	if (const Game *const game = selected_game()) {
		if (game->server) {
			if (pressed & BUTTON_A)
				bring(*game, request);
			else if (pressed & BUTTON_Y)
				open_offer(*game);
		} else if (pressed & BUTTON_A) {
			play(*game, request);
		} else if (pressed & BUTTON_X && tab_ == Games) {
			request.favorite = game->path;
		} else if (const PluginRow *const plugin = pressed & BUTTON_Y ? plugin_of(*game) : nullptr) {
			open_app_sheet(*plugin);
		} else if (pressed & BUTTON_Y) {
			details_ = game->path;
			details_line_ = 0;
		}
	}
}

// Going around the games passes by the bar, between the last row and the first. Whether the presses were for it.
bool Interface::move_to_bar(uint16_t pressed)
{
	const std::vector<Box> &boxes = games_.placement.boxes;
	if (boxes.empty())
		in_bar_ = true;
	if (pressed & BUTTON_LEFT_THUMB || (in_bar_ && pressed & BUTTON_A)) {
		ask_search();
		return true;
	}
	if (!in_bar_) {
		for (const uint16_t direction : { BUTTON_UP, BUTTON_DOWN }) {
			if (!(pressed & direction))
				continue;
			const float way = direction == BUTTON_DOWN ? 1.0f : -1.0f;
			if (way * (boxes[games_.placement.step(games_.selected, direction)].y - boxes[games_.selected].y) <= 0) {
				in_bar_ = true;
				return true;
			}
		}
		return false;
	}
	if (pressed & BUTTON_X && !looking_for_.empty())
		look_for("");
	if (!boxes.empty() && pressed & (BUTTON_UP | BUTTON_DOWN)) {
		in_bar_ = false;
		games_.selected = pressed & BUTTON_DOWN ? 0 : boxes.size() - 1;
	}
	return true;
}

// Starting a game ends the launcher, and with it what it's copying.
void Interface::play(const Game &game, Request &request)
{
	if (const PluginRow *const plugin = plugin_of(game))
		return open_plugin(*plugin, request);
	if (!progress_ || progress_->finished) {
		request.play = &game;
		return;
	}
	ask(game.name, texts_.get("leave_while_copying"), texts_.get("action_play"),
		[this, path = game.path](Request &r) { r.play = find(path); });
}

void Interface::ask_delete(const Game &game)
{
	ask(texts_.get("game_delete"), texts_.get("game_delete_confirm", { game.name }), texts_.get("action_delete"),
		[this, game](Request &request) {
			request.job = FileJob{ FileAction::Delete, game_files(game) };
			details_.clear();
		});
}

void Interface::update_details(uint16_t pressed, Request &request)
{
	constexpr size_t LINES = 3;
	details_line_ = move_along(details_line_, LINES, pressed, BACKWARD, FORWARD);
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

std::string Interface::kind_text(const Game &game) const
{
	if (game.kind == GameKind::Rom)
		return game.system;
	if (game.server)
		return texts_.get(game.kind == GameKind::Classic ? "platform_classic" : "platform_360");
	if (game.kind == GameKind::Classic)
		return texts_.get("format_classic");
	return texts_.get(game.kind == GameKind::Folder ? "format_folder" : game.kind == GameKind::Arcade ? "format_arcade" : "format_god");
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

// The game's own cover or a drawn one, cut to fit the box. A drawn one says which game it is, unless a name is near.
void Interface::cover(Canvas &canvas, const Box &box, const Game &game, float corner, ImDrawFlags corners, bool name, float strip) const
{
	const std::optional<ImTextureRef> own = own_art(game, Art::Cover);
	const float size = std::clamp(box.w * 0.12f, 13.0f, 24.0f);
	// The colors come from the top down, as the game does.
	const Download *const download = coming(game);
	const float share = download ? filled(game) : 0;
	const Box full = { box.x, box.y, box.w, box.h * share };
	if (!own) {
		// Alike for every game without one, with the icon in the middle of what the name leaves.
		if (name)
			strip = size * 2.2f;
		canvas.fill(box, NO_COVER, game.server ? 0.55f : 1, corner, corners);
		if (download) {
			canvas.clip(full);
			canvas.fill(box, theme_.accent, 0.35f, corner, corners);
			canvas.unclip();
			draw_edge(canvas, box, share, download->state == Download::Running);
		}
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
	const auto picture = [&](float strength) { canvas.image(box, *own, corner, corners, { left, top }, { left + across, top + shown }, strength); };
	if (!game.server)
		return picture(1);
	constexpr float DIMMED = 0.4f;
	canvas.fill(box, NO_COVER, 1, corner, corners);
	picture(DIMMED);
	if (!download)
		return;
	canvas.clip(full);
	picture(1);
	canvas.unclip();
	draw_edge(canvas, box, share, download->state == Download::Running);
}

void Interface::draw_home(Canvas &canvas, const Status &, float seconds)
{
	const std::vector<Tile> tiles = home_tiles();
	const Drive *const drive = hard_drive();
	// Where one often goes next.
	load_ahead(0, std::min<size_t>(games_.shown.size(), 28));
	ring(tiles[home_selected_].box, home_selected_, seconds);
	draw_ring(canvas, 0, 0);
	for (size_t i = 0; i < tiles.size(); i++) {
		const auto &[place, game, goes_to] = tiles[i];
		const Box box = zoomed(place, i);
		if (i != home_selected_)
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
			const Box button = { box.x + box.w - 26 - width, middle - 24, width, 48 };
			canvas.fill(button, theme_.accent, 1, radius() * 0.7f);
			canvas.text(Font::DisplayBold, 20, button.x + width / 2, middle, text_color_on(theme_.accent), action, Align::Center);
			canvas.text(Font::DisplayExtraBold, 34, box.x + 26, middle, INK, game->name, Align::Left, button.x - box.x - 50);
		} else {
			canvas.text(Font::DisplayBold, 22, box.x + 20, middle, INK, game->name, Align::Left, box.w - 40);
		}
	}
}

// Its first letter on a color of its own, unless it has a picture.
void Interface::draw_apps(Canvas &canvas, float seconds)
{
	const Placement &placement = apps_.placement;
	const bool placed = ring_placed_, rows = settings_.apps_list;
	ring(placement.boxes[apps_.selected], apps_.selected, seconds);
	const float target = placement.scroll(apps_.selected);
	if (!placed)
		apps_.scroll = target;
	approach(apps_.scroll, target, seconds);
	const float down = placement.view.y - apps_.scroll;
	canvas.clip({ 0, 94, 1280, 546 });
	draw_ring(canvas, placement.view.x, down);
	for (size_t i = 0; i < apps_.shown.size(); i++) {
		constexpr uint32_t COLORS[] = { 0xFFB27A, 0xB7A6FF, 0x7FD6C2, 0xF2CF4A, 0x8FC4FF, 0xFF9DB8 };
		const Game &app = *apps_.shown[i];
		Box box = zoomed(placement.boxes[i], i);
		box.x += placement.view.x;
		box.y += down;
		if (box.y > 640 || box.y + box.h < 94)
			continue;
		if (i != apps_.selected)
			canvas.shadow(box, radius(), theme_.shadow);
		canvas.fill(box, theme_.surface, 1, radius());
		const float size = rows ? 60 : 76, inset = rows ? 16 : 26;
		const Box icon = { box.x + (rows ? 20 : 26), box.y + inset, size, size };
		const std::optional<ImTextureRef> own = own_art(app, Art::Cover);
		if (own) {
			// The middle of the cover, where its picture is.
			canvas.image(icon, *own, small_radius() * 1.4f, 0, { 0.1f, 0.2f }, { 0.9f, 0.8f });
		} else {
			canvas.fill(icon, COLORS[art_seed(app) % std::size(COLORS)], 1, small_radius() * 1.4f);
			canvas.text(Font::DisplayExtraBold, size * 0.46f, icon.x + size / 2, icon.y + size / 2, 0x0D100F, first_letter(app.name), Align::Center);
		}
		const std::string kind = texts_.get(plugin_of(app) ? "app_plugin" : fold_text(app.path).contains("/emulators/") ? "app_emulator" : "app_program");
		if (rows) {
			canvas.text(Font::DisplayBold, 25, icon.x + size + 20, box.y + 34, INK, app.name, Align::Left, box.w - 400);
			canvas.text(Font::Text, 18, icon.x + size + 20, box.y + 62, DIM, kind);
			canvas.text(Font::Text, 18, box.x + box.w - 24, box.y + box.h / 2, DIM, app.size_bytes ? size_text(app) : "", Align::Right);
		} else {
			canvas.text(Font::DisplayBold, 28, box.x + 26, box.y + box.h - 68, INK, app.name, Align::Left, box.w - 52);
			canvas.text(Font::Text, 19, box.x + 26, box.y + box.h - 38, DIM, kind);
		}
	}
	canvas.unclip();
}

// The covers a little before they're in sight, a few in each frame, so that they're already there. Fewer than the console keeps.
void Interface::load_ahead(size_t from, size_t to)
{
	constexpr size_t EACH_FRAME = 4, AHEAD_MAX = 56;
	const size_t count = std::min(to - from, AHEAD_MAX);
	if (!count)
		return;
	const size_t middle = std::clamp(games_.selected, from, to - 1), half = count / 2;
	const size_t first = std::clamp(middle - std::min(middle, half), from, to - count);
	for (size_t i = 0; i < std::min(EACH_FRAME, count); i++)
		(void)own_art(*games_.shown[first + ahead_++ % count], Art::Cover);
}

void Interface::draw_grid(Canvas &canvas, Grid &grid, const Status &status, float seconds)
{
	const bool none = grid.shown.empty();
	if (none && tab_ == Apps) {
		canvas.text(Font::DisplayBold, 30, 640, 330, INK, texts_.get("apps_empty"), Align::Center);
		canvas.text(Font::Text, 20, 640, 376, DIM, texts_.get("apps_empty_note"), Align::Center);
		return;
	}
	if (tab_ == Apps)
		return draw_apps(canvas, seconds);
	const Layout layout = settings_.layout;
	const Placement &placement = grid.placement;
	// The bar is above the first row, but for the showcase, whose row goes sideways.
	const Box bar = layout == Layout::Showcase && !none ? Box{ 360, TOP_BAR, SEARCH_WIDTH - 40, SEARCH_BAR } : Box{ 0, 0, SEARCH_WIDTH, SEARCH_BAR };
	const bool typing = name_ && name_->live;
	const float bar_end = layout == Layout::List && !none ? LEFT + placement.view.w : RIGHT;
	const Box bar_there = layout == Layout::Showcase && !none ? bar : Box{ LEFT, TOP_BAR, bar.w, bar.h };
	if (none) {
		ring(bar_there, BAR, seconds);
		if (!typing)
			draw_ring(canvas, 0, 0);
		draw_search_bar(canvas, bar_there, bar_end);
		const bool searching = !looking_for_.empty() || games_shown() != GamesShown::All;
		canvas.text(Font::DisplayBold, 30, 640, 330, INK, texts_.get(searching ? "games_none_found" : "games_empty"), Align::Center);
		canvas.text(Font::Text, 20, 640, 376, DIM, texts_.get(searching ? "games_none_found_note" : "games_empty_note"), Align::Center);
		return;
	}
	const Game &chosen = *grid.shown[grid.selected];
	const bool placed = ring_placed_;
	const float target = in_bar_ && !placement.sideways ? 0 : placement.scroll(grid.selected);
	if (!placed)
		grid.scroll = target;
	approach(grid.scroll, target, seconds);
	const float across = placement.view.x - (placement.sideways ? grid.scroll : 0);
	const float down = placement.view.y - (placement.sideways ? 0 : grid.scroll);
	const Box in_row = { bar_there.x - across, bar_there.y - down, bar.w, bar.h };
	ring(!in_bar_ ? placement.boxes[grid.selected] : layout == Layout::Showcase ? in_row : bar, in_bar_ ? BAR : grid.selected, seconds);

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
	canvas.clip(layout == Layout::List ? Box{ shown.x - 8, shown.y - 8, shown.w + 16, shown.h + 8 } : shown);
	if (!typing && (layout != Layout::List || in_bar_))
		draw_ring(canvas, across, down);
	if (layout == Layout::Showcase)
		draw_search_bar(canvas, bar, bar_end);
	else if (bar.h + down > shown.y)
		draw_search_bar(canvas, { across, down, bar.w, bar.h }, bar_end);
	for (const Placement::Heading &heading : placement.headings) {
		const float x = heading.x + across, y = heading.y + down + 20;
		const Game &first = *grid.shown[heading.first];
		if (y < shown.y - 20 || y > shown.y + shown.h + 20 || x > 1280)
			continue;
		const float width = canvas.text(Font::DisplayBold, 24, x, y, INK, first.kind == GameKind::Rom ? first.system : texts_.get(first.kind == GameKind::Classic ? "platform_classic" : "platform_360"));
		canvas.text(Font::Text, 18, x + width + 12, y + 1, DIM, std::to_string(heading.count));
	}
	// Only what's in sight, however many games there are.
	const auto [from, to] = placement.in_sight(grid.scroll);
	load_ahead(from, to);
	for (size_t i = from; i < to; i++) {
		const Game &game = *grid.shown[i];
		Box box = layout == Layout::List ? placement.boxes[i] : zoomed(placement.boxes[i], i);
		box.x += across;
		box.y += down;
		if (box.y > shown.y + shown.h || box.y + box.h < shown.y || box.x > 1280 || box.x + box.w < 0)
			continue;
		if (layout == Layout::List) {
			draw_row(canvas, box, game, i == grid.selected && !in_bar_, status);
			continue;
		}
		if (i != grid.selected || in_bar_)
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
		if (game.server)
			draw_offer(canvas, { box.x, box.y, box.w, box.h - placement.label }, game, !label);
		if (label)
			canvas.text(Font::TextSemiBold, 18, box.x + 12, box.y + box.h - placement.label / 2, game.server ? DIM : INK, game.name, Align::Left, box.w - 24);
		if (game.favorite) {
			canvas.circle(box.x + box.w - 22, box.y + 22, 14, 0x0C0F0E, 0.78f);
			canvas.star(box.x + box.w - 22, box.y + 22, 9, STAR);
		}
	}
	canvas.unclip();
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
	canvas.text(Font::Text, 18, box.x + 450, middle, ink, kind_text(game), Align::Left, game.server ? 150 : 60);
	if (game.server) {
		const Download *const download = coming(game);
		canvas.text(Font::TextSemiBold, 18, box.x + 758, middle, ink, download ? download_text(*download) : texts_.get("download_get"), Align::Right, 220);
		canvas.text(Font::Text, 18, box.x + 852, middle, ink, game.size_bytes ? size_text(game) : "", Align::Right);
		return;
	}
	const auto column = [&](SortOrder order, float right, const std::string &text) {
		canvas.text(settings_.sort == order ? Font::TextSemiBold : Font::Text, 18, box.x + right, middle, ink, text, Align::Right);
	};
	column(SortOrder::PlayTime, 640, game.play_minutes ? time_text(game) : "");
	column(SortOrder::LastPlayed, 758, game.last_played ? date_text(game, status.now) : "");
	column(SortOrder::Size, 852, game.size_bytes ? size_text(game) : "");
}

void Interface::draw_facts(Canvas &canvas, const Game &game, const Status &status, float x, float y, float column, float size) const
{
	const Download *const download = coming(game);
	const std::pair<const char *, std::string> FACTS[] = { { "game_space", size_text(game) }, { "game_format", kind_text(game) },
		game.server ? std::pair("fact_server", server_name(game)) : std::pair("game_play_time", time_text(game)),
		game.server ? std::pair("fact_state", download ? download_text(*download) : texts_.get("fact_to_bring")) : std::pair("game_last_time", date_text(game, status.now)) };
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

} // namespace x360
