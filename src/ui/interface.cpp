// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/interface.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <iterator>

#include "core/navigation.h"
#include "ui/art.h"

namespace x360 {
namespace {

constexpr uint32_t INK = 0xF3F5F4, DIM = 0xB9C1BD, TAB_DIM = 0xAAB3AF, HINT = 0xDBE1DE, KEY_EDGE = 0x6D7672, STAR = 0xF2CF4A;
constexpr float LEFT = 64, WIDTH = 1152;
constexpr float PANEL = 400;

constexpr size_t RECENT = 3;

bool is_app(const Game &game)
{
	return game.path.contains("/Apps/") || game.path.contains("/Emulators/") || game.path.contains("/tools/");
}

uint32_t art_seed(const Game &game)
{
	uint32_t seed = game.title_id;
	for (const char c : game.name)
		seed = seed * 31 + static_cast<unsigned char>(c);
	return seed;
}

// Covers the same ground each second whatever the frame rate, slower as it gets there.
void approach(float &value, float target, float seconds)
{
	value += (target - value) * (1 - std::exp(-18 * seconds));
	if (std::fabs(target - value) < 0.2f)
		value = target;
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
	const auto same = std::find_if(grid.games.begin(), grid.games.end(), [&](const Game &g) { return g.path == selected; });
	if (same != grid.games.end())
		grid.selected = static_cast<size_t>(same - grid.games.begin());
	grid.selected = std::min(grid.selected, grid.games.empty() ? 0 : grid.games.size() - 1);
	grid.placement = place_games(games ? settings_.layout : Layout::Covers, games ? settings_.size : CoverSize::Medium, grid.games.size());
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
	recent_ = games_.games;
	sort_games(recent_, SortOrder::LastPlayed, false, false);
	recent_.resize(std::min(recent_.size(), RECENT));
	home_selected_ = std::min(home_selected_, home_tiles().size() - 1);
	if (!details_.empty() && !find(details_))
		details_.clear();
}

// The last played, in the design's places, then where to go next.
std::vector<Interface::Tile> Interface::home_tiles() const
{
	constexpr Box PLACES[RECENT] = { { LEFT, 116, 566, 344 }, { 642, 116, 281, 344 }, { 935, 116, 281, 344 } };
	std::vector<Tile> tiles;
	for (size_t i = 0; i < recent_.size(); i++)
		tiles.push_back({ PLACES[i], &recent_[i], Home });
	const float top = recent_.empty() ? 116.0f : 472.0f;
	tiles.push_back({ { LEFT, top, 566, 148 }, nullptr, Games });
	tiles.push_back({ { 642, top, 574, 148 }, nullptr, Apps });
	return tiles;
}

std::vector<Interface::Option> Interface::options() const
{
	static const std::vector<const char *> DIRECTIONS[] = { { "direction_az", "direction_za" }, { "direction_newest", "direction_oldest" },
		{ "direction_largest", "direction_smallest" }, { "direction_largest", "direction_smallest" } };
	return {
		{ "option_layout", { "layout_covers", "layout_mosaic", "layout_showcase", "layout_list" }, static_cast<int>(settings_.layout) },
		{ "option_size", { "size_small", "size_medium", "size_large" }, static_cast<int>(settings_.size) },
		{ "option_sort", { "sort_name", "game_last_time", "game_play_time", "game_space" }, static_cast<int>(settings_.sort) },
		{ "option_direction", DIRECTIONS[static_cast<int>(settings_.sort)], settings_.reversed },
		{ "option_favorites_first", { "state_no", "state_yes" }, settings_.favorites_first },
	};
}

void Interface::set_option(size_t line, int value)
{
	switch (line) {
	case 0: settings_.layout = static_cast<Layout>(value); break;
	case 1: settings_.size = static_cast<CoverSize>(value); break;
	case 2: settings_.sort = static_cast<SortOrder>(value); break;
	case 3: settings_.reversed = value; break;
	default: settings_.favorites_first = value; break;
	}
}

// Every change shows at once behind the panel.
void Interface::update_panel(uint16_t pressed, Request &request)
{
	const std::vector<Option> lines = options();
	if (pressed & BUTTON_UP && panel_line_ > 0)
		panel_line_--;
	if (pressed & BUTTON_DOWN && panel_line_ + 1 < lines.size())
		panel_line_++;
	const Settings before = settings_;
	const Option &line = lines[panel_line_];
	const int count = static_cast<int>(line.values.size());
	if (pressed & (BUTTON_RIGHT_SHOULDER | BUTTON_RIGHT))
		set_option(panel_line_, (line.value + 1) % count);
	else if (pressed & (BUTTON_LEFT_SHOULDER | BUTTON_LEFT))
		set_option(panel_line_, (line.value + count - 1) % count);
	if (pressed & BUTTON_Y)
		settings_ = {};
	if (settings_ != before) {
		const Game *const game = selected_game();
		arrange(games_, game ? game->path : "");
		ring_placed_ = false;
		request.save_settings = true;
	}
	if (pressed & BUTTON_B)
		panel_open_ = false;
}

Request Interface::update(uint16_t pressed)
{
	Request request;
	if (panel_open_) {
		update_panel(pressed, request);
		return request;
	}
	if (!details_.empty()) {
		if (pressed & BUTTON_B)
			details_.clear();
		else if (pressed & BUTTON_A)
			request.favorite = details_;
		ring_placed_ = false;
		return request;
	}

	const Tab was = tab_;
	if (pressed & BUTTON_RIGHT_SHOULDER)
		tab_ = static_cast<Tab>((tab_ + 1) % TAB_COUNT);
	if (pressed & BUTTON_LEFT_SHOULDER)
		tab_ = static_cast<Tab>((tab_ + TAB_COUNT - 1) % TAB_COUNT);
	if (pressed & BUTTON_B)
		tab_ = Home;
	if (tab_ != was) {
		ring_placed_ = false;
		return request;
	}
	if (pressed & BUTTON_START && tab_ == Games) {
		panel_open_ = true;
		panel_line_ = 0;
		return request;
	}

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
		if (pressed & BUTTON_A && !tiles[at].game) {
			tab_ = tiles[at].goes_to;
			ring_placed_ = false;
			return request;
		}
	} else {
		Grid &grid = this->grid();
		for (const uint16_t direction : { BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT }) {
			if (pressed & direction)
				grid.selected = grid.placement.step(grid.selected, direction);
		}
	}
	if (const Game *const game = selected_game()) {
		if (pressed & BUTTON_A)
			request.play = game;
		else if (pressed & BUTTON_Y)
			details_ = game->path;
	}
	return request;
}

std::string Interface::size_text(const Game &game) const
{
	if (!game.size_bytes)
		return "…";
	const bool large = game.size_bytes >= 1'000'000'000;
	const uint64_t tenths = game.size_bytes / (large ? 100'000'000 : 100'000);
	std::string text = std::to_string(tenths / 10);
	if (large)
		text += texts_.get("decimal_point") + std::to_string(tenths % 10);
	return text + (large ? " GB" : " MB");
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

void Interface::draw_ring(Canvas &canvas, float across, float down) const
{
	Box box = ring_;
	box.x += across;
	box.y += down;
	const auto radius = static_cast<float>(theme_.corner_radius);
	canvas.outline(box.grown(4), theme_.background_top, radius + 4, 4);
	canvas.outline(box.grown(8), panel_open_ ? 0x8B9590 : theme_.accent, radius + 8, 4);
}

void Interface::draw(const Status &status, float width, float seconds)
{
	Canvas canvas(width);
	if (theme_.background_top == theme_.background_bottom)
		canvas.fill({ 0, 0, 1280, 720 }, theme_.background_top);
	else
		canvas.gradient({ 0, 0, 1280, 720 }, theme_.background_top, theme_.background_bottom);
	const Game *const details = find(details_);
	if (details)
		draw_details(canvas, *details, status);
	else if (tab_ == Home)
		draw_home(canvas, status, seconds);
	else
		draw_grid(canvas, grid(), status, seconds);
	draw_bar(canvas, status);
	draw_panel(canvas, seconds);
	draw_hints(canvas, status);
}

void Interface::draw_bar(Canvas &canvas, const Status &status) const
{
	constexpr float MIDDLE = 60;
	const auto key = [&](float x, const char *name) {
		const float width = Canvas::text_width(Font::TextSemiBold, 16, name) + 20;
		canvas.outline({ x, MIDDLE - 14, width, 28 }, KEY_EDGE, 8, 2);
		canvas.text(Font::TextSemiBold, 16, x + 10, MIDDLE, DIM, name);
		return width;
	};
	float x = LEFT;
	x += key(x, "LB") + 30;
	const char *const NAMES[TAB_COUNT] = { "tab_home", "tab_games", "tab_apps" };
	for (int i = 0; i < TAB_COUNT; i++) {
		const bool here = i == tab_;
		x += canvas.text(here ? Font::DisplayExtraBold : Font::Text, here ? 34 : 24, x, MIDDLE, here ? INK : TAB_DIM,
				 texts_.get(NAMES[i]))
			+ 30;
	}
	key(x, "RB");

	float right = LEFT + WIDTH;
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
	float x = LEFT;
	const auto hint = [&](const char *button, uint32_t color, const char *text) {
		const bool letter = !button[1];
		const float size = letter ? 17 : 14, width = letter ? 28 : Canvas::text_width(Font::DisplayExtraBold, size, button) + 20;
		canvas.fill({ x, MIDDLE - 14, width, 28 }, color, 1, 14);
		canvas.text(Font::DisplayExtraBold, size, x + width / 2, MIDDLE, 0x0D100F, button, Align::Center);
		x += width + 10;
		x += canvas.text(Font::Text, 18, x, MIDDLE, HINT, texts_.get(text)) + 30;
	};
	constexpr uint32_t GREEN = 0x5FD17C, RED = 0xF0776A, YELLOW = 0xF2CF4A, GRAY = 0xC3CBC7;
	if (panel_open_) {
		hint("LB RB", GRAY, "options_change");
		hint("Y", YELLOW, "options_reset");
		hint("B", RED, "options_close");
		return;
	}
	if (const Game *const game = find(details_)) {
		hint("A", GREEN, game->favorite ? "game_unfavorite" : "game_favorite");
		hint("B", RED, "action_back");
		return;
	}
	const Game *const game = selected_game();
	if (game)
		hint("A", GREEN, tab_ == Apps ? "action_open" : "action_play");
	else if (tab_ == Home)
		hint("A", GREEN, "action_open");
	if (game)
		hint("Y", YELLOW, "action_details");
	if (tab_ != Home)
		hint("B", RED, "action_back");
	if (tab_ == Games)
		hint("START", GRAY, "options");
	canvas.text(Font::Text, 16, LEFT + WIDTH, MIDDLE, DIM, status.note, Align::Right, LEFT + WIDTH - x);
}

void Interface::draw_home(Canvas &canvas, const Status &status, float seconds)
{
	const auto radius = static_cast<float>(theme_.corner_radius);
	const std::vector<Tile> tiles = home_tiles();
	for (size_t i = 0; i < tiles.size(); i++) {
		const auto &[box, game, goes_to] = tiles[i];
		canvas.shadow(box, radius, theme_.shadow);
		if (!game) {
			canvas.fill(box, theme_.surface, 1, radius);
			const bool apps = goes_to == Apps;
			canvas.text(Font::DisplayBold, 26, box.x + 24, box.y + 40, INK, texts_.get(apps ? "tab_apps" : "home_all_games"));
			const size_t count = (apps ? apps_ : games_).games.size();
			canvas.text(Font::Text, 20, box.x + 24, box.y + 72, DIM, texts_.get("home_installed", { std::to_string(count) }));
			if (!apps && !status.hard_drive_free.empty())
				canvas.text(Font::Text, 20, box.x + box.w - 24, box.y + 72, DIM,
					"HD: " + texts_.get("files_free", { status.hard_drive_free }), Align::Right);
			continue;
		}
		const bool large = i == 0;
		// The cover's middle, as the tile is wider than a cover.
		const float shown = std::min(1.0f, box.h / box.w * 3 / 4), top = (1 - shown) * 0.45f;
		canvas.image(box, drawn_cover(art_seed(*game)), radius, 0, { 0, top }, { 1, top + shown });
		const float strip = large ? 92 : 62;
		canvas.fill({ box.x, box.y + box.h - strip, box.w, strip }, 0x0A0C0E, 0.74f, radius, ImDrawFlags_RoundCornersBottom);
		const float middle = box.y + box.h - strip / 2;
		if (large) {
			const std::string action = texts_.get(game->last_played ? "action_continue" : "action_play");
			const float width = Canvas::text_width(Font::DisplayBold, 20, action) + 48;
			const Box button = { box.x + box.w - 26 - width, middle - 24, width, 48 };
			canvas.fill(button, theme_.accent, 1, radius * 0.7f);
			canvas.text(Font::DisplayBold, 20, button.x + width / 2, middle, text_color_on(theme_.accent), action, Align::Center);
			canvas.text(Font::DisplayExtraBold, 34, box.x + 26, middle, INK, game->name, Align::Left, button.x - box.x - 50);
		} else {
			canvas.text(Font::DisplayBold, 22, box.x + 20, middle, INK, game->name, Align::Left, box.w - 40);
		}
	}
	ring(tiles[home_selected_].box, seconds);
	draw_ring(canvas, 0, 0);
}

void Interface::draw_facts(Canvas &canvas, const Game &game, const Status &status, float x, float y, float column, float size) const
{
	const std::string kind = texts_.get(game.kind == GameKind::Folder ? "format_folder" : game.kind == GameKind::Arcade ? "format_arcade" : "format_god");
	const std::pair<const char *, std::string> FACTS[] = { { "game_space", size_text(game) }, { "game_format", kind },
		{ "game_play_time", time_text(game) }, { "game_last_time", date_text(game, status.now) } };
	for (size_t i = 0; i < std::size(FACTS); i++) {
		const float left = x + static_cast<float>(i % 2) * column, top = y + static_cast<float>(i / 2) * (size + 48);
		canvas.text(Font::Text, 18, left, top, DIM, texts_.get(FACTS[i].first));
		canvas.text(Font::DisplayBold, size, left, top + 16 + size / 2, INK, FACTS[i].second, Align::Left, column - 16);
	}
}

void Interface::draw_details(Canvas &canvas, const Game &game, const Status &status)
{
	const auto radius = static_cast<float>(theme_.corner_radius);
	constexpr Box COVER = { LEFT, 116, 378, 504 };
	constexpr float X = LEFT + 378 + 48;
	canvas.shadow(COVER, radius, theme_.shadow);
	canvas.image(COVER, drawn_cover(art_seed(game)), radius);
	canvas.text(Font::DisplayExtraBold, 52, X, 146, INK, game.name, Align::Left, LEFT + WIDTH - X);
	draw_facts(canvas, game, status, X, 206, 312, 32);
	const Box row = { X, 564, 460, 56 };
	canvas.fill(row, theme_.accent, 1, radius * 0.6f);
	canvas.text(Font::TextSemiBold, 20, row.x + 22, row.y + row.h / 2, text_color_on(theme_.accent),
		texts_.get(game.favorite ? "game_unfavorite" : "game_favorite"));
}

void Interface::draw_panel(Canvas &canvas, float seconds)
{
	approach(panel_shown_, panel_open_ ? 1 : 0, seconds);
	if (std::fabs(panel_shown_ - (panel_open_ ? 1.0f : 0.0f)) < 0.004f)
		panel_shown_ = panel_open_ ? 1 : 0;
	if (panel_shown_ <= 0)
		return;
	const Box box = { 1280 - PANEL * panel_shown_, 0, PANEL, 720 };
	for (int i = 1; i <= 6; i++)
		canvas.fill({ box.x - static_cast<float>(i) * 7, 0, static_cast<float>(i) * 7, 720 }, 0x000000, 0.09f);
	canvas.fill(box, theme_.background_bottom);
	const float x = box.x + 32;
	canvas.text(Font::DisplayExtraBold, 30, x, 54, INK, texts_.get("options_title", { texts_.get("tab_games") }), Align::Left, PANEL - 64);
	const std::vector<Option> lines = options();
	const auto radius = static_cast<float>(theme_.corner_radius);
	for (size_t i = 0; i < lines.size(); i++) {
		const Option &line = lines[i];
		const Box row = { x, 102 + static_cast<float>(i) * 96, PANEL - 64, 84 };
		const bool here = i == panel_line_;
		canvas.fill(row, theme_.surface, 1, radius);
		if (here) {
			canvas.outline(row.grown(4), theme_.background_bottom, radius + 4, 4);
			canvas.outline(row.grown(8), theme_.accent, radius + 8, 4);
		}
		canvas.text(Font::Text, 17, row.x + 20, row.y + 21, DIM, texts_.get(line.name));
		canvas.text(Font::DisplayBold, 24, row.x + 20, row.y + 46, INK, texts_.get(line.values[static_cast<size_t>(line.value)]), Align::Left,
			here ? 186 : 300);
		for (size_t v = 0; v < line.values.size(); v++)
			canvas.fill({ row.x + 20 + static_cast<float>(v) * 23, row.y + 67, 18, 4 }, static_cast<int>(v) == line.value ? theme_.accent : track(), 1, 2);
		for (int side = 0; here && side < 2; side++) {
			const Box key = { row.x + row.w - 110 + static_cast<float>(side) * 50, row.y + 22, 44, 40 };
			canvas.outline(key, 0x8B9590, 10, 2);
			canvas.text(Font::TextSemiBold, 17, key.x + key.w / 2, key.y + key.h / 2, INK, side ? "RB" : "LB", Align::Center);
		}
	}
}

// A game as a line of the list.
void Interface::draw_row(Canvas &canvas, const Box &box, const Game &game, bool selected, const Status &status) const
{
	const float middle = box.y + box.h / 2, art = box.h - 10;
	const uint32_t ink = selected && !panel_open_ ? text_color_on(theme_.accent) : INK;
	if (selected)
		canvas.fill(box, panel_open_ ? raised() : theme_.accent, 1, static_cast<float>(theme_.corner_radius) * 0.6f);
	canvas.image({ box.x + 8, box.y + 5, art * 0.75f, art }, drawn_cover(art_seed(game)), 6);
	const float name = box.x + 22 + art * 0.75f;
	canvas.text(Font::TextSemiBold, 20, name, middle, ink, game.name, Align::Left, box.x + 408 - name);
	if (game.favorite) {
		canvas.circle(box.x + 426, middle, 12, 0x161B19);
		canvas.star(box.x + 426, middle, 8, STAR);
	}
	const char *const kind = game.kind == GameKind::Folder ? "format_folder" : game.kind == GameKind::Arcade ? "format_arcade" : "format_god";
	canvas.text(Font::Text, 18, box.x + 450, middle, ink, texts_.get(kind), Align::Left, 60);
	const auto column = [&](SortOrder order, float right, const std::string &text) {
		canvas.text(settings_.sort == order ? Font::TextSemiBold : Font::Text, 18, box.x + right, middle, ink, text, Align::Right);
	};
	column(SortOrder::PlayTime, 640, game.play_minutes ? time_text(game) : "");
	column(SortOrder::LastPlayed, 758, game.last_played ? date_text(game, status.now) : "");
	column(SortOrder::Size, 852, game.size_bytes ? size_text(game) : "");
}

void Interface::draw_grid(Canvas &canvas, Grid &grid, const Status &status, float seconds)
{
	if (grid.games.empty()) {
		canvas.text(Font::DisplayBold, 30, 640, 330, INK, texts_.get(tab_ == Apps ? "apps_empty" : "games_empty"), Align::Center);
		canvas.text(Font::Text, 20, 640, 376, DIM, texts_.get(tab_ == Apps ? "apps_empty_note" : "games_empty_note"), Align::Center);
		return;
	}
	const Layout layout = tab_ == Apps ? Layout::Covers : settings_.layout;
	const Placement &placement = grid.placement;
	const Game &chosen = grid.games[grid.selected];
	const auto radius = static_cast<float>(theme_.corner_radius);
	const bool placed = ring_placed_;
	ring(placement.boxes[grid.selected], seconds);
	const float target = placement.scroll(grid.selected);
	if (!placed)
		grid.scroll = target;
	approach(grid.scroll, target, seconds);
	const float across = placement.view.x - (placement.sideways ? grid.scroll : 0);
	const float down = placement.view.y - (placement.sideways ? 0 : grid.scroll);

	if (layout == Layout::Showcase) {
		canvas.image({ 0, 0, 1280, 720 }, drawn_cover(art_seed(chosen)), 0, 0, { 0, 0.3f }, { 1, 0.72f }, 0.2f);
		constexpr Box COVER = { LEFT, 108, 252, 336 };
		canvas.shadow(COVER, radius, theme_.shadow);
		canvas.image(COVER, drawn_cover(art_seed(chosen)), radius);
		canvas.text(Font::DisplayExtraBold, 52, 360, 196, INK, chosen.name, Align::Left, LEFT + WIDTH - 360);
		draw_facts(canvas, chosen, status, 360, 258, 248, 26);
	}
	if (layout == Layout::List) {
		constexpr Box COVER = { 968, 104, 248, 331 };
		canvas.shadow(COVER, radius, theme_.shadow);
		canvas.image(COVER, drawn_cover(art_seed(chosen)), radius);
	}

	// The list ends at its last row; the others leave room for the ring and the shadows.
	const Box shown = layout == Layout::List ? placement.view : Box{ 0, 94, 1280, 546 };
	canvas.clip(shown);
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
		canvas.shadow(box, radius, theme_.shadow);
		const ImTextureRef cover = drawn_cover(art_seed(game));
		if (layout == Layout::Mosaic) {
			const float part = std::min(1.0f, box.h / box.w * 3 / 4), top = (1 - part) * 0.45f;
			canvas.image(box, cover, radius, 0, { 0, top }, { 1, top + part });
			canvas.fill({ box.x, box.y + box.h - placement.label, box.w, placement.label }, 0x0A0C0E, 0.74f, std::min(radius, placement.label / 2),
				ImDrawFlags_RoundCornersBottom);
		} else {
			if (placement.label > 0)
				canvas.fill(box, theme_.surface, 1, radius);
			canvas.image({ box.x, box.y, box.w, box.h - placement.label }, cover, radius, placement.label > 0 ? ImDrawFlags_RoundCornersTop : 0);
		}
		if (placement.label > 0)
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
