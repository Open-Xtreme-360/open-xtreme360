// SPDX-License-Identifier: GPL-3.0-or-later
#include "screen_cost.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

// From the address sanitizer, whose own header not every compiler comes with.
extern "C" int __sanitizer_install_malloc_and_free_hooks(void (*made)(const volatile void *, size_t), void (*freed)(const volatile void *));

namespace {

unsigned long allocations;
[[maybe_unused]] const int counting = __sanitizer_install_malloc_and_free_hooks([](const volatile void *, size_t) { allocations++; }, [](const volatile void *) {});

struct Kind {
	const char *name;
	double ScreenCost::*value;
	double most;  // for any screen, old or new
	double slack; // over what it was, besides the twentieth
};
constexpr Kind KINDS[] = {
	{ "layers", &ScreenCost::layers, 9, 0.02 },
	{ "triangles", &ScreenCost::triangles, 20000, 20 },
	{ "commands", &ScreenCost::commands, 80, 1 },
	{ "allocations", &ScreenCost::allocations, 20, 4 },
};

// A triangle's area inside the rectangle it's clipped to.
double painted(std::vector<ImVec2> shape, const ImVec4 &clip)
{
	const auto cut = [&shape](float ImVec2::*axis, float at, bool above) {
		std::vector<ImVec2> left;
		for (size_t i = 0; i < shape.size(); i++) {
			const ImVec2 a = shape[i], b = shape[(i + 1) % shape.size()];
			const bool a_in = above ? a.*axis >= at : a.*axis <= at, b_in = above ? b.*axis >= at : b.*axis <= at;
			if (a_in)
				left.push_back(a);
			if (a_in != b_in) {
				const float part = (at - a.*axis) / (b.*axis - a.*axis);
				left.push_back({ a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part });
			}
		}
		shape = std::move(left);
	};
	cut(&ImVec2::x, clip.x, true);
	cut(&ImVec2::x, clip.z, false);
	cut(&ImVec2::y, clip.y, true);
	cut(&ImVec2::y, clip.w, false);
	double twice = 0;
	for (size_t i = 0; i < shape.size(); i++) {
		const ImVec2 a = shape[i], b = shape[(i + 1) % shape.size()];
		twice += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
	}
	return std::abs(twice) / 2;
}

} // namespace

unsigned long allocations_so_far() { return allocations; }

ScreenCost cost_of(const ImDrawData &data, unsigned long made)
{
	ScreenCost cost{ .allocations = static_cast<double>(made) };
	double area = 0;
	for (const ImDrawList *const list : data.CmdLists) {
		for (const ImDrawCmd &command : list->CmdBuffer) {
			cost.commands += command.ElemCount > 0;
			cost.triangles += command.ElemCount / 3;
			ImVec4 clip = command.ClipRect;
			clip = { std::max(clip.x, 0.0f), std::max(clip.y, 0.0f), std::min(clip.z, data.DisplaySize.x), std::min(clip.w, data.DisplaySize.y) };
			const ImDrawIdx *const index = &list->IdxBuffer[static_cast<int>(command.IdxOffset)];
			const ImDrawVert *const vertex = &list->VtxBuffer[static_cast<int>(command.VtxOffset)];
			for (unsigned i = 0; i < command.ElemCount; i += 3)
				area += painted({ vertex[index[i]].pos, vertex[index[i + 1]].pos, vertex[index[i + 2]].pos }, clip);
		}
	}
	cost.layers = area / (static_cast<double>(data.DisplaySize.x) * data.DisplaySize.y);
	return cost;
}

ScreenCosts::ScreenCosts(std::string file)
	: file_(std::move(file))
{
	std::ifstream in(file_);
	for (std::string line; std::getline(in, line);) {
		std::istringstream words(line);
		std::string screen;
		ScreenCost cost;
		if (words >> screen >> cost.layers >> cost.triangles >> cost.commands >> cost.allocations)
			kept_[screen] = cost;
	}
}

void ScreenCosts::add(const std::string &screen, const ScreenCost &cost) { now_[screen] = cost; }

bool ScreenCosts::save() const
{
	bool good = true;
	for (const auto &[screen, cost] : now_) {
		for (const Kind &kind : KINDS) {
			if (cost.*kind.value <= kind.most)
				continue;
			printf("%s: %.2f %s, and no screen may have more than %.2f\n", screen.c_str(), cost.*kind.value, kind.name, kind.most);
			good = false;
		}
	}
	if (!good)
		return false;
	std::ofstream out(file_);
	out << "# What each screen costs in a frame. tests/screen_cost.h says what each number is, and docs/performance.md how to change them.\n"
		   "# screen layers triangles commands allocations\n";
	for (const auto &[screen, cost] : now_) {
		char line[160];
		snprintf(line, sizeof line, "%s %.2f %.0f %.0f %.0f\n", screen.c_str(), cost.layers, cost.triangles, cost.commands, cost.allocations);
		out << line;
	}
	return out.good();
}

int ScreenCosts::compare() const
{
	int worse = 0;
	for (const auto &[screen, cost] : now_) {
		const auto before = kept_.find(screen);
		if (before == kept_.end()) {
			printf("%s: a new screen, with no cost kept yet\n", screen.c_str());
			worse++;
			continue;
		}
		bool good = true;
		for (const Kind &kind : KINDS) {
			const double was = before->second.*kind.value, limit = std::min(kind.most, was * 1.05 + kind.slack);
			if (cost.*kind.value <= limit)
				continue;
			printf("%s: %.2f %s, and it was %.2f\n", screen.c_str(), cost.*kind.value, kind.name, was);
			good = false;
		}
		worse += !good;
	}
	return worse;
}
