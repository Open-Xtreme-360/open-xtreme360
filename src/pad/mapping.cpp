// SPDX-License-Identifier: GPL-3.0-or-later
#include "pad/mapping.h"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace x360 {
namespace {

// With so many missing in a row, whoever holds it gave up or it has no more.
constexpr int SKIPS_MAX = 5;

bool is_stick(PadOutput output) { return output >= PadLX; }
bool is_trigger(PadOutput output) { return output == PadLT || output == PadRT; }

// What this button could come from, of what's held.
PadSource source_for(PadOutput output, uint32_t moved)
{
	const PadSource button = { static_cast<uint8_t>(moved >> 24), static_cast<uint8_t>(moved >> 16) };
	PadSource axis = { static_cast<uint8_t>(moved >> 8), static_cast<uint8_t>(moved) };
	if (is_stick(output)) {
		// It was asked for the way that counts up, so the whole axis goes that way.
		if (axis.kind == FromAxisUpper)
			axis.kind = FromAxis;
		else if (axis.kind == FromAxisLower)
			axis.kind = FromAxisBack;
		return axis;
	}
	// Some triggers are a button too, which says less.
	if (is_trigger(output))
		return axis.kind ? axis : button;
	return button.kind ? button : axis;
}

bool same_way(const PadSource &a, const PadSource &b)
{
	return a.kind == b.kind && a.index == b.index && a.kind;
}

uint32_t model_of(const PadProfile &profile)
{
	return uint32_t{ profile.model[0] } << 24 | uint32_t{ profile.model[1] } << 16 | uint32_t{ profile.model[2] } << 8 | profile.model[3];
}

bool for_all_games(const PadProfile &profile) { return std::all_of(std::begin(profile.title), std::end(profile.title), [](uint8_t byte) { return !byte; }); }

uint32_t count_of(const ControllersLink &link)
{
	const uint32_t count = link.count;
	return std::min(count, CONTROLLER_PROFILES_MAX);
}

// The driver reads them at the next report.
void announce(ControllersLink &link, uint32_t count)
{
	std::atomic_thread_fence(std::memory_order_seq_cst);
	link.count = count;
	std::atomic_thread_fence(std::memory_order_seq_cst);
	link.changes = link.changes + 1;
}

} // namespace

PadMapping::PadMapping(const PadProfile &now)
	: profile_(now), steps_({ PadA, PadB, PadX, PadY, PadLB, PadRB, PadLT, PadRT, PadBack, PadStart, PadUp, PadDown, PadLeft, PadRight, PadLX, PadLY, PadRX,
		  PadRY, PadLS, PadRS, PadGuide })
{
	std::fill(std::begin(profile_.from), std::end(profile_.from), PadSource{});
}

PadMapping::PadMapping(const PadProfile &now, PadOutput only) : profile_(now), steps_({ only }) {}

bool PadMapping::good() const
{
	return ended() && (steps_.size() == 1 ? !skipped_ : profile_.from[PadA].kind && profile_.from[PadB].kind);
}

float PadMapping::time_left() const { return std::clamp(1 - waited_ / SKIP_SECONDS, 0.0f, 1.0f); }

void PadMapping::next()
{
	step_++;
	source_ = {};
	resting_ = repeated_ = false;
	waited_ = held_ = 0;
}

void PadMapping::update(uint32_t moved, float seconds)
{
	if (ended())
		return;
	if (!moved && !source_.kind) {
		resting_ = true;
		held_ = 0;
		waited_ += seconds;
		if (waited_ < SKIP_SECONDS)
			return;
		if (++skipped_ == SKIPS_MAX)
			step_ = steps_.size() - 1;
		return next();
	}
	// What ended the last one is still held.
	if (!resting_)
		return;
	if (moved) {
		held_ += seconds;
		const bool all = steps_.size() > 1;
		if (held_ >= BACK_SECONDS && all && step_) {
			step_ -= 2; // next() then goes one ahead
			next();
			profile_.from[asked()] = {};
			skipped_ = 0;
			return;
		}
		PadSource source = source_for(asked(), moved);
		// A trigger's axis comes a little after its button.
		if (!source.kind || (is_trigger(asked()) && source_.kind >= FromAxis && source.kind < FromAxis))
			return;
		const auto taken = [&](PadOutput other) { return other != asked() && same_way(profile_.from[other], source); };
		repeated_ = all && std::any_of(steps_.begin(), steps_.begin() + static_cast<std::ptrdiff_t>(step_), taken);
		if (!repeated_)
			source_ = source;
		waited_ = 0;
		return;
	}
	PadSource &place = profile_.from[asked()];
	if (steps_.size() == 1) {
		for (PadSource &other : profile_.from) {
			if (&other != &place && same_way(other, source_))
				other = place;
		}
	}
	place = source_;
	skipped_ = 0;
	next();
}

const PadProfile *own_profile(const ControllersLink &link, uint32_t model)
{
	const PadProfile *const end = link.profiles + count_of(link);
	const PadProfile *const found = std::find_if(link.profiles, end, [&](const PadProfile &one) { return model_of(one) == model && for_all_games(one); });
	return found == end ? nullptr : found;
}

bool keep_profile(ControllersLink &link, const PadProfile &profile)
{
	uint32_t count = count_of(link), at = count;
	if (const PadProfile *const own = own_profile(link, model_of(profile)))
		at = static_cast<uint32_t>(own - link.profiles);
	else if (count++ == CONTROLLER_PROFILES_MAX)
		return false;
	link.profiles[at] = profile;
	link.profiles[at].flags = 0;
	announce(link, count);
	return true;
}

void drop_profile(ControllersLink &link, uint32_t model)
{
	const PadProfile *const own = own_profile(link, model);
	if (!own)
		return;
	const uint32_t last = count_of(link) - 1;
	link.profiles[own - link.profiles] = link.profiles[last];
	announce(link, last);
}

std::string profiles_file(const ControllersLink &link)
{
	return "XPADPRF1" + std::string(reinterpret_cast<const char *>(link.profiles), count_of(link) * sizeof(PadProfile));
}

} // namespace x360
