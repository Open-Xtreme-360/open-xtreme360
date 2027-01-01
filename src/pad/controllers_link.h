// SPDX-License-Identifier: GPL-3.0-or-later
// What the controllers plug-in's driver shows in its own memory, as in its src/pad/link.h. The launcher maps the buttons
// of the controllers it drives.
#pragma once
#include <cstdint>

namespace x360 {

// What can be mapped, each from one of the controller's own sources.
enum PadOutput { PadUp, PadDown, PadLeft, PadRight, PadStart, PadBack, PadLS, PadRS, PadLB, PadRB, PadGuide, PadA, PadB, PadX, PadY, PadLT, PadRT, PadLX, PadLY,
	PadRX, PadRY, PadOutputCount };
enum PadSourceKind : uint8_t { FromNothing, FromButton, FromHat, FromAxis, FromAxisBack, FromAxisUpper, FromAxisLower };
struct PadSource {
	uint8_t kind = FromNothing, index = 0;
	bool operator==(const PadSource &) const = default;
};

// Bytes only, as in the file that keeps them.
struct PadProfile {
	uint8_t model[4] = {}; // the maker's number and the model's
	uint8_t title[4] = {}; // the game it's for; 0 for all
	uint8_t dead[2] = {};  // how much of each stick's way does nothing, in 255ths
	uint8_t rumble = 100;  // in percent
	uint8_t flags = 0;
	PadSource from[PadOutputCount] = {};
	uint8_t unused[2] = {};
};
static_assert(sizeof(PadProfile) == 56);

constexpr uint32_t CONTROLLERS_VERSION = 3, CONTROLLER_PROFILES_MAX = 64, CONTROLLER_PLACES = 4;

struct ControllerShown {
	volatile uint32_t kind;  // 0 for none
	volatile uint32_t model;
	volatile uint32_t stage;
	volatile uint32_t user;  // which player it is, from 0
	volatile uint32_t descriptor_bytes;
	volatile uint32_t reports;
	volatile uint32_t moved; // while it's quiet, what's held: a button or the D-pad in the upper half, and an axis in the lower
	PadProfile profile;      // the one in use
	uint8_t descriptor[1024];
	uint8_t report[64];
};

struct ControllersLink {
	char magic[16];
	uint32_t resident[6]; // as in any resident plug-in
	uint32_t version;
	volatile uint32_t refused, unlocked, parked, offers, restarts;
	volatile uint32_t quiet;   // the launcher's: those to keep from every game and screen, a bit each
	volatile uint32_t changes; // the launcher's: one more once the profiles are others
	volatile uint32_t count;
	PadProfile profiles[CONTROLLER_PROFILES_MAX];
	ControllerShown pads[CONTROLLER_PLACES];
};

} // namespace x360
