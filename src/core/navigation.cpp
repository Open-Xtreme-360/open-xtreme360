// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/navigation.h"

#include <cstdlib>

namespace x360 {
namespace {

// A stick counts from halfway and lets go a little before it, so that one resting near the edge doesn't flicker.
constexpr int PUSHED = 16000;
constexpr int RELEASED = 11000;
constexpr uint32_t FIRST_REPEAT_MS = 380;
constexpr uint32_t REPEAT_MS = 110;
constexpr uint32_t FAST_REPEAT_MS = 45;
constexpr uint32_t FAST_AFTER = 8;
constexpr uint32_t HOLD_MS = 400;
constexpr uint16_t DIRECTIONS = BUTTON_UP | BUTTON_DOWN | BUTTON_LEFT | BUTTON_RIGHT;

// The one direction a stick points in, or 0. A diagonal goes the way it leans most.
uint16_t direction(int x, int y, uint16_t before)
{
	const bool vertical = std::abs(y) >= std::abs(x);
	const int amount = vertical ? y : x;
	const uint16_t way = vertical ? (y > 0 ? BUTTON_UP : BUTTON_DOWN) : (x > 0 ? BUTTON_RIGHT : BUTTON_LEFT);
	return std::abs(amount) >= (before == way ? RELEASED : PUSHED) ? way : 0;
}

} // namespace

uint16_t Navigation::update(const PadState &pad, uint32_t time_ms, bool hold_b)
{
	const uint16_t left = direction(pad.left_x, pad.left_y, stick_);
	stick_ = left ? left : direction(pad.right_x, pad.right_y, stick_);
	const uint16_t now = pad.buttons | stick_;
	auto pressed = static_cast<uint16_t>(now & ~held_);
	const auto way = static_cast<uint16_t>(now & DIRECTIONS);
	if (way != (held_ & DIRECTIONS)) {
		next_ms_ = time_ms + FIRST_REPEAT_MS;
		repeats_ = 0;
	} else if (way && static_cast<int32_t>(time_ms - next_ms_) >= 0) {
		pressed |= way;
		next_ms_ = time_ms + (++repeats_ > FAST_AFTER ? FAST_REPEAT_MS : REPEAT_MS);
	}
	held_ = now;
	let_go_ = false;
	if (pressed & BUTTON_B && hold_b) {
		pressed &= static_cast<uint16_t>(~BUTTON_B);
		b_since_ms_ = time_ms;
		waiting_ = true;
	}
	if (waiting_ && !(now & BUTTON_B)) {
		waiting_ = false;
		let_go_ = true;
	}
	const uint32_t held_ms = waiting_ ? time_ms - b_since_ms_ : 0;
	if (held_ms >= HOLD_MS) {
		waiting_ = false;
		pressed |= BUTTON_B;
	}
	holding_ = waiting_ ? static_cast<float>(held_ms) / static_cast<float>(HOLD_MS) : 0;
	return pressed;
}

size_t move_along(size_t at, size_t count, uint16_t pressed, uint16_t backward, uint16_t forward)
{
	if (!count)
		return 0;
	at = at < count ? at : count - 1;
	if (pressed & backward)
		at = (at + count - 1) % count;
	if (pressed & forward)
		at = (at + 1) % count;
	return at;
}

} // namespace x360
