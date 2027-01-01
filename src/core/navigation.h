// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace x360 {

// The buttons' bits as the console gives them.
enum : uint16_t {
	BUTTON_UP = 0x0001,
	BUTTON_DOWN = 0x0002,
	BUTTON_LEFT = 0x0004,
	BUTTON_RIGHT = 0x0008,
	BUTTON_START = 0x0010,
	BUTTON_BACK = 0x0020,
	BUTTON_LEFT_THUMB = 0x0040,
	BUTTON_RIGHT_THUMB = 0x0080,
	BUTTON_LEFT_SHOULDER = 0x0100,
	BUTTON_RIGHT_SHOULDER = 0x0200,
	BUTTON_A = 0x1000,
	BUTTON_B = 0x2000,
	BUTTON_X = 0x4000,
	BUTTON_Y = 0x8000,
};

// Where a list isn't beside anything, its sides move along it too.
constexpr uint16_t BACKWARD = BUTTON_UP | BUTTON_LEFT, FORWARD = BUTTON_DOWN | BUTTON_RIGHT;

// Where the presses lead in a list of so many, its end being followed by its start.
size_t move_along(size_t at, size_t count, uint16_t pressed, uint16_t backward = BUTTON_UP, uint16_t forward = BUTTON_DOWN);

struct PadState {
	uint16_t buttons = 0;
	int16_t left_x = 0, left_y = 0, right_x = 0, right_y = 0; // up and right are positive
};

// Turns what a controller holds into presses. Either stick works as the directional pad, and a direction that's held
// repeats, faster after a while, so that a long list goes by quickly. B has to be held for a moment where it closes
// something, so that it isn't closed by accident.
class Navigation {
public:
	// The buttons pressed since the last call, repeats included. time_ms may wrap around.
	uint16_t update(const PadState &pad, uint32_t time_ms, bool hold_b = false);
	// How much of the time it takes B has been held for, from 0 to 1.
	float holding() const { return holding_; }
	// Whether B was let go too soon, in the last call.
	bool let_go() const { return let_go_; }

private:
	uint16_t held_ = 0;
	uint16_t stick_ = 0;
	uint32_t next_ms_ = 0;
	uint32_t repeats_ = 0;
	uint32_t b_since_ms_ = 0;
	float holding_ = 0;
	bool waiting_ = false, let_go_ = false;
};

} // namespace x360
