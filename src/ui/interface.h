// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/language.h"
#include "core/library.h"
#include "core/settings.h"
#include "core/theme.h"
#include "ui/canvas.h"
#include "ui/layout.h"

namespace x360 {

// What the screens show that comes from the console.
struct Status {
	std::string clock;
	std::string hard_drive_free; // such as "412 GB"
	std::string note;            // at the bottom right
	uint32_t controllers = 0;
	int64_t now = 0; // seconds since 1970, to tell today from yesterday
	bool has_avatar = false;
	ImTextureRef avatar; // square, on a transparent background
};

// What a press asks of the launcher. Empty if nothing.
struct Request {
	const Game *play = nullptr; // good until the next set_library
	std::string favorite;       // the path of the game to turn it on or off for
	bool save_settings = false;
};

// The screens: what's selected, how it moves and how it's drawn. It knows nothing of the console, so a PC draws it too.
class Interface {
public:
	Interface(Theme theme, Texts texts, Settings settings)
		: theme_(std::move(theme)), texts_(std::move(texts)), settings_(settings)
	{
	}

	// Keeps what's selected on the same game, if it's still there.
	void set_library(const std::vector<Game> &games);
	// Takes the buttons just pressed.
	Request update(uint16_t pressed);
	const Settings &settings() const { return settings_; }
	void draw(const Status &status, float width, float seconds);

private:
	enum Tab { Home, Games, Apps, TAB_COUNT };
	struct Grid {
		std::vector<Game> games;
		Placement placement;
		size_t selected = 0;
		float scroll = 0;
	};
	struct Tile {
		Box box;
		const Game *game = nullptr;
		Tab goes_to = Home;
	};

	// A line of the options panel: its texts' keys, and which value is on.
	struct Option {
		const char *name;
		std::vector<const char *> values;
		int value;
	};

	uint32_t raised() const;
	uint32_t track() const;
	std::vector<Option> options() const;
	void set_option(size_t line, int value);
	void arrange(Grid &grid, const std::string &selected);
	const Game *find(const std::string &path) const;
	const Game *selected_game() const;
	void update_panel(uint16_t pressed, Request &request);
	std::string size_text(const Game &game) const;
	std::string time_text(const Game &game) const;
	std::string date_text(const Game &game, int64_t now) const;
	void ring(const Box &target, float seconds);
	void draw_bar(Canvas &canvas, const Status &status) const;
	void draw_hints(Canvas &canvas, const Status &status) const;
	void draw_home(Canvas &canvas, const Status &status, float seconds);
	void draw_grid(Canvas &canvas, Grid &grid, const Status &status, float seconds);
	void draw_row(Canvas &canvas, const Box &box, const Game &game, bool selected, const Status &status) const;
	void draw_facts(Canvas &canvas, const Game &game, const Status &status, float x, float y, float column, float size) const;
	void draw_details(Canvas &canvas, const Game &game, const Status &status);
	void draw_panel(Canvas &canvas, float seconds);
	void draw_ring(Canvas &canvas, float across, float down) const;
	std::vector<Tile> home_tiles() const;
	Grid &grid() { return tab_ == Apps ? apps_ : games_; }

	Theme theme_;
	Texts texts_;
	Settings settings_;
	Tab tab_ = Home;
	Grid games_, apps_;
	std::vector<Game> recent_; // the last played, newest first
	size_t home_selected_ = 0;
	std::string details_; // the path of the game whose details show, or empty
	bool panel_open_ = false;
	float panel_shown_ = 0; // from 0, away, to 1
	size_t panel_line_ = 0;
	Box ring_; // where the focus is on its way to the selected tile
	bool ring_placed_ = false;
};

} // namespace x360
