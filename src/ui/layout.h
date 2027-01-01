// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <vector>

#include "core/settings.h"

namespace x360 {

struct Box {
	float x = 0, y = 0, w = 0, h = 0;
	Box grown(float by) const { return { x - by, y - by, w + 2 * by, h + 2 * by }; }
};

// Where each game goes in a layout, from the view's top left corner, in the design's 1280x720 units.
struct Placement {
	std::vector<Box> boxes;
	Box view;        // the part of the screen they show through
	float label = 0; // height at the bottom of each box that the name takes
	bool sideways = false; // it scrolls across rather than down
	// Where each group's title goes, its first game's box being below.
	struct Heading {
		float x = 0, y = 0;
		size_t first = 0, count = 0;
	};
	std::vector<Heading> headings;
	static constexpr float HEADING = 46;
	float head = 0; // what's above the first row, and goes away with it

	// How far to scroll to keep this one in sight, with what's around it.
	float scroll(size_t selected) const;
	// Makes room above all of it.
	void put_head(float height);
	// Those that may be in sight with this much scrolled.
	std::pair<size_t, size_t> in_sight(float scrolled) const;
	// The next one in a direction, a BUTTON_ of navigation.h. Past the end of a row comes the next row, and past the last of
	// all, the first.
	size_t step(size_t from, uint16_t direction) const;
};

// names is whether covers and mosaics have room for each name.
Placement place_games(Layout layout, CoverSize size, size_t count, bool names = true);
// The same for groups of so many games each, one after the other with room for their titles.
Placement place_groups(Layout layout, CoverSize size, const std::vector<size_t> &counts, bool names = true);
Placement place_apps(bool list, size_t count);

} // namespace x360
