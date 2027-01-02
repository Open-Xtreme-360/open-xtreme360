// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/layout.h"

#include <algorithm>
#include <cmath>

#include "core/navigation.h"

namespace x360 {
namespace {

constexpr float LEFT = 64, TOP = 104, WIDTH = 1152, HEIGHT = 520;

void place_covers(Placement &placement, size_t size, size_t count, bool names)
{
	constexpr size_t COLUMNS[] = { 9, 7, 5 };
	constexpr float GAP = 26;
	const size_t columns = COLUMNS[size];
	const float w = (WIDTH - GAP * static_cast<float>(columns - 1)) / static_cast<float>(columns);
	placement.label = size && names ? 52 : 0;
	const float h = w * 4 / 3 + placement.label;
	for (size_t i = 0; i < count; i++)
		placement.boxes.push_back({ static_cast<float>(i % columns) * (w + GAP), static_cast<float>(i / columns) * (h + GAP), w, h });
}

// The first takes four cells and the sixth two; the rest fill in around them.
void place_mosaic(Placement &placement, size_t size, size_t count, bool names)
{
	constexpr size_t COLUMNS[] = { 8, 6, 4 }, ROWS[] = { 4, 3, 2 };
	constexpr float GAP = 24;
	const size_t columns = COLUMNS[size], rows = ROWS[size];
	const float w = (WIDTH - GAP * static_cast<float>(columns - 1)) / static_cast<float>(columns);
	const float h = (HEIGHT - GAP * static_cast<float>(rows - 1)) / static_cast<float>(rows);
	placement.label = names ? 40 : 0;
	std::vector<bool> used;
	size_t first_free = 0;
	for (size_t i = 0; i < count; i++) {
		const size_t across = i == 0 || i == 5 ? 2 : 1, down = i == 0 ? 2 : 1;
		for (size_t cell = first_free;; cell++) {
			const size_t x = cell % columns, y = cell / columns;
			used.resize(std::max(used.size(), (y + down) * columns));
			bool fits = x + across <= columns;
			for (size_t c = 0; fits && c < across * down; c++)
				fits = !used[cell + c % across + c / across * columns];
			if (!fits)
				continue;
			for (size_t c = 0; c < across * down; c++)
				used[cell + c % across + c / across * columns] = true;
			placement.boxes.push_back({ static_cast<float>(x) * (w + GAP), static_cast<float>(y) * (h + GAP),
				static_cast<float>(across) * (w + GAP) - GAP, static_cast<float>(down) * (h + GAP) - GAP });
			break;
		}
		while (first_free < used.size() && used[first_free])
			first_free++;
	}
}

void place_showcase(Placement &placement, size_t size, size_t count)
{
	constexpr float WIDTHS[] = { 82, 96, 114 };
	constexpr float GAP = 22;
	const float w = WIDTHS[size], h = w * 4 / 3;
	placement.sideways = true;
	for (size_t i = 0; i < count; i++)
		placement.boxes.push_back({ static_cast<float>(i) * (w + GAP), HEIGHT - h, w, h });
}

void place_list(Placement &placement, size_t size, size_t count)
{
	constexpr float HEIGHTS[] = { 46, 60, 82 };
	constexpr size_t FIT[] = { 10, 8, 6 };
	constexpr float GAP = 4;
	const float h = HEIGHTS[size];
	placement.view.w = 868;
	placement.view.h = static_cast<float>(FIT[size]) * (h + GAP) - GAP;
	for (size_t i = 0; i < count; i++)
		placement.boxes.push_back({ 0, static_cast<float>(i) * (h + GAP), placement.view.w, h });
}

} // namespace

Placement place_games(Layout layout, CoverSize size, size_t count, bool names)
{
	Placement placement;
	placement.view = { LEFT, TOP, WIDTH, HEIGHT };
	placement.boxes.reserve(count);
	const auto index = static_cast<size_t>(size);
	switch (layout) {
	case Layout::Covers: place_covers(placement, index, count, names); break;
	case Layout::Mosaic: place_mosaic(placement, index, count, names); break;
	case Layout::Showcase: place_showcase(placement, index, count); break;
	case Layout::List: place_list(placement, index, count); break;
	}
	return placement;
}

Placement place_groups(Layout layout, CoverSize size, const std::vector<size_t> &counts, bool names)
{
	constexpr float BETWEEN = 20;
	Placement all = place_games(layout, size, 0, names);
	float at = 0;
	for (const size_t count : counts) {
		const Placement group = place_games(layout, size, count, names);
		const float x = all.sideways ? at : 0, y = all.sideways ? 0 : at;
		const float title = all.sideways && count ? group.boxes[0].y - Placement::HEADING : y;
		all.headings.push_back({ x, title, all.boxes.size(), count });
		float end = at;
		for (Box box : group.boxes) {
			box.x += x;
			box.y += all.sideways ? 0 : y + Placement::HEADING;
			end = std::max(end, all.sideways ? box.x + box.w : box.y + box.h);
			all.boxes.push_back(box);
		}
		at = end + BETWEEN;
	}
	return all;
}

Placement place_apps(bool list, size_t count)
{
	constexpr size_t COLUMNS = 3;
	const size_t columns = list ? 1 : COLUMNS;
	const float gap = list ? 16 : 24, h = list ? 92 : 236;
	const float w = (WIDTH - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
	Placement placement;
	placement.view = { LEFT, TOP + 12, WIDTH, HEIGHT - 12 };
	for (size_t i = 0; i < count; i++)
		placement.boxes.push_back({ static_cast<float>(i % columns) * (w + gap), static_cast<float>(i / columns) * (h + gap), w, h });
	return placement;
}

void Placement::put_head(float height)
{
	head = height;
	for (Box &box : boxes)
		box.y += height;
	for (Heading &heading : headings)
		heading.y += height;
}

// More than are in a row, so that those out of order, as in a mosaic, aren't missed.
constexpr size_t ROUND = 24;

std::pair<size_t, size_t> Placement::in_sight(float scrolled) const
{
	const float seen = sideways ? 1280 : 720;
	const auto first = std::partition_point(boxes.begin(), boxes.end(), [&](const Box &box) { return (sideways ? box.x + box.w : box.y + box.h) < scrolled - 200; });
	const auto last = std::partition_point(first, boxes.end(), [&](const Box &box) { return (sideways ? box.x : box.y) < scrolled + seen + 200; });
	const auto at = static_cast<size_t>(first - boxes.begin()), end = static_cast<size_t>(last - boxes.begin());
	return { at - std::min(at, ROUND), std::min(boxes.size(), end + ROUND) };
}

float Placement::scroll(size_t selected) const
{
	if (selected >= boxes.size())
		return 0;
	const Box &box = boxes[selected];
	// The last ones, as any of them may reach further.
	float end = 0;
	for (size_t i = boxes.size() - std::min(boxes.size(), ROUND); i < boxes.size(); i++)
		end = std::max(end, sideways ? boxes[i].x + boxes[i].w : boxes[i].y + boxes[i].h);
	const float seen = sideways ? view.w : view.h;
	// Four before it stay in sight when it goes sideways, two in a list, and else its row comes first.
	const float before = sideways ? 4 * (box.w + 14) : view.w < WIDTH ? 2 * (box.h + 4) : 0;
	// A group's title shows with its first row.
	float start = sideways ? box.x : box.y;
	for (const Heading &heading : headings) {
		if (!sideways && start > heading.y && start - heading.y <= HEADING + 1)
			start = heading.y;
	}
	if (!sideways && start <= head + 1)
		start = 0;
	return std::clamp(start - before, 0.0f, std::max(0.0f, end - seen));
}

size_t Placement::step(size_t from, uint16_t direction) const
{
	if (from >= boxes.size())
		return from;
	constexpr float SAME = 0.5f; // two rows are never this close
	const Box &a = boxes[from];
	const bool across = direction & (BUTTON_LEFT | BUTTON_RIGHT);
	const float way = direction & (BUTTON_LEFT | BUTTON_UP) ? -1.0f : 1.0f;
	// The one that costs the least among those that may be next, or none.
	const auto nearest = [&](const auto &cost_of) {
		size_t best = boxes.size();
		float best_cost = INFINITY;
		for (size_t i = 0; i < boxes.size(); i++) {
			if (const float cost = cost_of(boxes[i]); cost < best_cost) {
				best_cost = cost;
				best = i;
			}
		}
		return best;
	};
	size_t next = nearest([&](const Box &b) {
		// Past this one's edge, and across only among those beside it.
		const float ahead = across ? way > 0 ? b.x - (a.x + a.w) : a.x - (b.x + b.w) : way > 0 ? b.y - (a.y + a.h) : a.y - (b.y + b.h);
		if (ahead < 0 || (across && (b.y >= a.y + a.h || b.y + b.h <= a.y)))
			return INFINITY;
		return ahead * 4 + (across ? std::fabs(b.y - a.y) : std::fabs(b.x + b.w / 2 - (a.x + a.w / 2)));
	});
	if (next < boxes.size())
		return next;
	constexpr float ROW = 2000; // more than the screen is wide
	if (across) {
		next = nearest([&](const Box &b) { return way * (b.y - a.y) > SAME ? way * (b.y * ROW + b.x) : INFINITY; });
		return next < boxes.size() ? next : nearest([&](const Box &b) { return way * (b.y * ROW + b.x); });
	}
	// Round to the row at the other side, the nearest in it.
	const Box &edge = boxes[nearest([&](const Box &b) { return way > 0 ? b.y : -(b.y + b.h); })];
	return nearest([&](const Box &b) {
		const float off = way > 0 ? b.y - edge.y : edge.y + edge.h - (b.y + b.h);
		return off > SAME ? INFINITY : std::fabs(b.x + b.w / 2 - (a.x + a.w / 2));
	});
}

} // namespace x360
