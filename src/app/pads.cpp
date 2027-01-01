// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/launcher.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "app/remote.h"
#include "pad/models.h"
#include "platform/xbox/console.h"

namespace x360 {

void Launcher::name_pad(uint32_t user)
{
	const uint32_t model = identify_pad(user).value_or(0);
	pad_names_[user] = pad_name(model);
	char text[96];
	snprintf(text, sizeof text, "controller %u: %08X, %s", static_cast<unsigned>(user + 1), static_cast<unsigned>(model), pad_names_[user].c_str());
	log(text);
	snprintf(text, sizeof text, "%04X:%04X, %s", static_cast<unsigned>(model >> 16), static_cast<unsigned>(model & 0xFFFF), pad_names_[user].c_str());
	tell("Controller " + std::to_string(user + 1) + ":", text);
}

// The controllers plug-in's for this player, or -1.
int Launcher::place_of(uint32_t user) const
{
	for (uint32_t i = 0; controllers_ && i < CONTROLLER_PLACES; i++) {
		if (controllers_->pads[i].kind && controllers_->pads[i].user == user)
			return static_cast<int>(i);
	}
	return -1;
}

uint16_t Launcher::read_pads()
{
	PadState pad;
	uint32_t here = 0;
	status_.pads.clear();
	const auto larger = [](int16_t a, int16_t b) { return std::abs(int{ a }) > std::abs(int{ b }) ? a : b; };
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		INPUT_STATE input = {};
		if (XamInputGetState(i, 0, &input) != ERROR_SUCCESS)
			continue;
		here |= 1u << i;
		const auto &now = input.gamepad;
		if (!(pads_were_ & 1u << i))
			name_pad(i);
		if (now.buttons)
			last_pad_ = i;
		status_.pads.insert(i == last_pad_ ? status_.pads.begin() : status_.pads.end(), { pad_names_[i], now.buttons, now.left_trigger, now.right_trigger, now.thumb_lx, now.thumb_ly, now.thumb_rx, now.thumb_ry, place_of(i) });
		pad.buttons |= now.buttons;
		pad.left_x = larger(now.thumb_lx, pad.left_x);
		pad.left_y = larger(now.thumb_ly, pad.left_y);
		pad.right_x = larger(now.thumb_rx, pad.right_x);
		pad.right_y = larger(now.thumb_ry, pad.right_y);
	}
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		if (pads_were_ & ~here & 1u << i)
			tell("Controller " + std::to_string(i + 1) + ":", "out");
	}
	pads_were_ = here;
	uint16_t pressed = navigation_.update(pad, static_cast<uint32_t>(
		std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count()), interface_.b_closes());
	status_.holding_b = navigation_.holding();
	if (navigation_.let_go())
		interface_.say("hold_b");
#ifdef XTREME360_DEV
	if (auto more = remote.presses.take())
		presses_.insert(presses_.end(), more->begin(), more->end());
#endif
	constexpr uint32_t FRAMES_EACH = 12;
	static uint32_t frame = 0;
	if (++frame % FRAMES_EACH == 0 && !presses_.empty()) {
		pressed |= presses_.front();
		presses_.erase(presses_.begin());
	}
	return pressed;
}

} // namespace x360
