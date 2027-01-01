// SPDX-License-Identifier: GPL-3.0-or-later
// What a screen asks of the console in each frame, and whether that's more than it used to be.
#pragma once
#include <map>
#include <string>

#include "imgui.h"

struct ScreenCost {
	double layers = 0; // how many times over the whole screen is painted, for the GPU
	double triangles = 0, commands = 0;
	double allocations = 0; // each may wait for another thread to leave the heap
};

// Of the whole program so far.
unsigned long allocations_so_far();
ScreenCost cost_of(const ImDrawData &data, unsigned long allocations);

// The costs kept in a file, a screen on each line.
class ScreenCosts {
public:
	explicit ScreenCosts(std::string file);
	void add(const std::string &screen, const ScreenCost &cost);
	// Keeps what was added as the new costs. False if a screen is over what any may cost.
	bool save() const;
	// Says what got worse, and how many screens did.
	int compare() const;

private:
	std::string file_;
	std::map<std::string, ScreenCost> kept_, now_;
};
