// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "pad/controllers_link.h"

namespace x360 {

// Asks for a controller's buttons, one at a time. Each is taken when it's let go of, one the controller doesn't have is
// skipped after a while, and holding goes back to the one before.
class PadMapping {
public:
	static constexpr float SKIP_SECONDS = 8, BACK_SECONDS = 2;

	// Of every button, beginning with none.
	explicit PadMapping(const PadProfile &now);
	// Of one alone. If another had its source, they trade.
	PadMapping(const PadProfile &now, PadOutput only);

	// moved is as the driver shows it.
	void update(uint32_t moved, float seconds);

	bool ended() const { return step_ == steps_.size(); }
	// It ended with enough to be used. Otherwise nothing is to change.
	bool good() const;
	PadOutput asked() const { return steps_[step_]; }
	size_t step() const { return step_; }
	size_t steps() const { return steps_.size(); }
	float time_left() const; // from 1 to 0, when it's skipped
	bool repeated() const { return repeated_; } // what was pressed is another's already
	const PadProfile &profile() const { return profile_; }

private:
	void next();

	PadProfile profile_;
	std::vector<PadOutput> steps_;
	size_t step_ = 0;
	PadSource source_;       // what's held, if it can be the one asked for
	bool resting_ = false;   // everything was let go of since the last one
	bool repeated_ = false;
	float waited_ = 0, held_ = 0;
	int skipped_ = 0;        // in a row
};

// The one saved for this model, or null.
const PadProfile *own_profile(const ControllersLink &link, uint32_t model);
// Puts it among those the driver uses, in place of the model's. False if there's no room.
bool keep_profile(ControllersLink &link, const PadProfile &profile);
// Back to what the driver knows of the model.
void drop_profile(ControllersLink &link, uint32_t model);
// Those the driver uses, as the file it reads at its start.
std::string profiles_file(const ControllersLink &link);

} // namespace x360
