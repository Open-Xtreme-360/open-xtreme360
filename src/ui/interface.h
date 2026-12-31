// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/language.h"
#include "core/library.h"
#include "core/theme.h"
#include "ui/canvas.h"

namespace x360 {

// What the screens show that comes from the console.
struct Status {
	std::string clock;
	std::string hard_drive_free; // such as "412 GB"
	std::string note;            // at the bottom right
	uint32_t controllers = 0;
	bool has_avatar = false;
	ImTextureRef avatar; // square, on a transparent background
};

// The screens: what's selected, how it moves and how it's drawn. It knows nothing of the console, so a PC draws it too.
class Interface {
public:
	Interface(Theme theme, Texts texts) : theme_(std::move(theme)), texts_(std::move(texts)) {}

	// Keeps what's selected on the same game, if it's still there.
	void set_library(const std::vector<Game> &games);
	// Takes the buttons just pressed. Returns the game to start, or null; it's good until the next set_library.
	const Game *update(uint16_t pressed);
	void draw(const Status &status, float width, float seconds);

private:
	enum Tab { Home, Games, Apps, TAB_COUNT };
	struct Grid {
		std::vector<Game> games;
		size_t selected = 0;
		float scroll = 0;
	};
	struct Tile {
		Box box;
		const Game *game = nullptr;
		Tab goes_to = Home;
	};

	uint32_t raised() const;
	void ring(const Box &target, float seconds);
	void draw_bar(Canvas &canvas, const Status &status) const;
	void draw_hints(Canvas &canvas, const Status &status) const;
	void draw_home(Canvas &canvas, const Status &status, float seconds);
	void draw_grid(Canvas &canvas, Grid &grid, float seconds);
	void draw_ring(Canvas &canvas, float top_offset) const;
	std::vector<Tile> home_tiles() const;
	Grid &grid() { return tab_ == Apps ? apps_ : games_; }

	Theme theme_;
	Texts texts_;
	Tab tab_ = Home;
	Grid games_, apps_;
	std::vector<Game> recent_; // the last played, newest first
	size_t home_selected_ = 0;
	Box ring_; // where the focus is on its way to the selected tile
	bool ring_placed_ = false;
};

} // namespace x360
