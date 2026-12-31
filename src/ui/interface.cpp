// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/interface.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/navigation.h"
#include "ui/art.h"

namespace x360 {
namespace {

constexpr uint32_t INK = 0xF3F5F4, DIM = 0xB9C1BD, TAB_DIM = 0xAAB3AF, HINT = 0xDBE1DE, KEY_EDGE = 0x6D7672;
constexpr float LEFT = 64, WIDTH = 1152;

constexpr size_t COLUMNS = 7;
constexpr float GRID_TOP = 104, GRID_HEIGHT = 520, GAP = 18;
constexpr float COVER_WIDTH = (WIDTH - GAP * (COLUMNS - 1)) / COLUMNS;
constexpr float COVER_HEIGHT = COVER_WIDTH * 4 / 3, LABEL = 52, CELL = COVER_HEIGHT + LABEL + GAP;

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

float row_scroll(size_t selected, size_t count)
{
	const float end = static_cast<float>((count + COLUMNS - 1) / COLUMNS) * CELL - GAP;
	return std::min(static_cast<float>(selected / COLUMNS) * CELL, std::max(0.0f, end - GRID_HEIGHT));
}

} // namespace

// A step above the surface, for what sits on it.
uint32_t Interface::raised() const
{
	uint32_t color = 0;
	for (int shift = 0; shift < 24; shift += 8)
		color |= std::min(255u, (theme_.surface >> shift & 0xFF) + 18) << shift;
	return color;
}

void Interface::set_library(const std::vector<Game> &games)
{
	const auto fill = [&](Grid &grid, bool apps) {
		const std::string selected = grid.selected < grid.games.size() ? grid.games[grid.selected].path : "";
		grid.games.clear();
		std::copy_if(games.begin(), games.end(), std::back_inserter(grid.games),
			[apps](const Game &game) { return is_app(game) == apps; });
		const auto same = std::find_if(grid.games.begin(), grid.games.end(), [&](const Game &g) { return g.path == selected; });
		if (same != grid.games.end())
			grid.selected = static_cast<size_t>(same - grid.games.begin());
		grid.selected = std::min(grid.selected, grid.games.empty() ? 0 : grid.games.size() - 1);
	};
	fill(games_, false);
	fill(apps_, true);
	recent_ = games_.games;
	sort_games(recent_, SortOrder::LastPlayed, false, false);
	recent_.resize(std::min(recent_.size(), RECENT));
	home_selected_ = std::min(home_selected_, home_tiles().size() - 1);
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

const Game *Interface::update(uint16_t pressed)
{
	const Tab was = tab_;
	if (pressed & BUTTON_RIGHT_SHOULDER)
		tab_ = static_cast<Tab>((tab_ + 1) % TAB_COUNT);
	if (pressed & BUTTON_LEFT_SHOULDER)
		tab_ = static_cast<Tab>((tab_ + TAB_COUNT - 1) % TAB_COUNT);
	if (pressed & BUTTON_B)
		tab_ = Home;
	if (tab_ != was) {
		ring_placed_ = false;
		return nullptr;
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
		if (!(pressed & BUTTON_A))
			return nullptr;
		if (tiles[at].game)
			return tiles[at].game;
		tab_ = tiles[at].goes_to;
		ring_placed_ = false;
		return nullptr;
	}

	Grid &grid = this->grid();
	const size_t count = grid.games.size();
	size_t &at = grid.selected;
	if (!count)
		return nullptr;
	if (pressed & BUTTON_LEFT && at % COLUMNS != 0)
		at--;
	if (pressed & BUTTON_RIGHT && at % COLUMNS != COLUMNS - 1 && at + 1 < count)
		at++;
	if (pressed & BUTTON_UP && at >= COLUMNS)
		at -= COLUMNS;
	// To the last one, if the row below ends before this column.
	if (pressed & BUTTON_DOWN && at / COLUMNS != (count - 1) / COLUMNS)
		at = std::min(at + COLUMNS, count - 1);
	return pressed & BUTTON_A ? &grid.games[at] : nullptr;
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

void Interface::draw_ring(Canvas &canvas, float offset) const
{
	Box box = ring_;
	box.y -= offset;
	const auto radius = static_cast<float>(theme_.corner_radius);
	canvas.outline(box.grown(4), theme_.background_top, radius + 4, 4);
	canvas.outline(box.grown(8), theme_.accent, radius + 8, 4);
}

void Interface::draw(const Status &status, float width, float seconds)
{
	Canvas canvas(width);
	if (theme_.background_top == theme_.background_bottom)
		canvas.fill({ 0, 0, 1280, 720 }, theme_.background_top);
	else
		canvas.gradient({ 0, 0, 1280, 720 }, theme_.background_top, theme_.background_bottom);
	if (tab_ == Home)
		draw_home(canvas, status, seconds);
	else
		draw_grid(canvas, grid(), seconds);
	draw_bar(canvas, status);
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
		canvas.circle(x + 14, MIDDLE, 14, color);
		canvas.text(Font::DisplayExtraBold, 17, x + 14, MIDDLE, 0x0D100F, button, Align::Center);
		x += 38;
		x += canvas.text(Font::Text, 18, x, MIDDLE, HINT, texts_.get(text)) + 30;
	};
	const bool on_game = tab_ == Home ? home_selected_ < recent_.size() : tab_ == Games;
	if (tab_ == Home || !(tab_ == Apps ? apps_ : games_).games.empty())
		hint("A", 0x5FD17C, on_game ? "action_play" : "action_open");
	if (tab_ != Home)
		hint("B", 0xF0776A, "action_back");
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
	draw_ring(canvas, 0);
}

void Interface::draw_grid(Canvas &canvas, Grid &grid, float seconds)
{
	if (grid.games.empty()) {
		canvas.text(Font::DisplayBold, 30, 640, 330, INK, texts_.get(tab_ == Apps ? "apps_empty" : "games_empty"), Align::Center);
		canvas.text(Font::Text, 20, 640, 376, DIM, texts_.get(tab_ == Apps ? "apps_empty_note" : "games_empty_note"), Align::Center);
		return;
	}
	const auto radius = static_cast<float>(theme_.corner_radius);
	const auto place = [](size_t i) {
		return Box{ LEFT + static_cast<float>(i % COLUMNS) * (COVER_WIDTH + GAP), GRID_TOP + static_cast<float>(i / COLUMNS) * CELL,
			COVER_WIDTH, COVER_HEIGHT + LABEL };
	};
	const bool placed = ring_placed_;
	ring(place(grid.selected), seconds);
	const float target = row_scroll(grid.selected, grid.games.size());
	if (!placed)
		grid.scroll = target;
	approach(grid.scroll, target, seconds);

	canvas.clip({ 0, 94, 1280, 546 });
	// Only the rows in sight, however many games there are.
	const size_t first = static_cast<size_t>(std::max(0.0f, grid.scroll / CELL)) * COLUMNS;
	const size_t last = std::min(grid.games.size(), first + 4 * COLUMNS);
	for (size_t i = first; i < last; i++) {
		const Game &game = grid.games[i];
		Box box = place(i);
		box.y -= grid.scroll;
		if (box.y > 640)
			break;
		if (box.y + box.h < 94)
			continue;
		canvas.shadow(box, radius, theme_.shadow);
		canvas.fill(box, theme_.surface, 1, radius);
		canvas.image({ box.x, box.y, box.w, COVER_HEIGHT }, drawn_cover(art_seed(game)), radius, ImDrawFlags_RoundCornersTop);
		canvas.text(Font::TextSemiBold, 18, box.x + 12, box.y + COVER_HEIGHT + LABEL / 2, INK, game.name, Align::Left, box.w - 24);
	}
	draw_ring(canvas, grid.scroll);
	canvas.unclip();
}

} // namespace x360
