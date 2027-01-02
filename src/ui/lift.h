// SPDX-License-Identifier: GPL-3.0-or-later
// How much closer each card is: the chosen one comes forward, a little past its place, as the ones before go back.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "ui/motion.h"

namespace x360 {

class Lift {
public:
	// Once a frame. At once if the cards are in another place, or if they weren't drawn in the last frame.
	void follow(size_t chosen, int place, uint32_t frame, float seconds, bool at_once = false)
	{
		const bool stays = count_ && !at_once && !still && place == place_ && frame == frame_ + 1;
		place_ = place;
		frame_ = frame;
		if (!stays) {
			cards_[0] = { chosen, 1, 0 };
			count_ = 1;
			return;
		}
		choose(chosen);
		constexpr float STEP = 1 / 120.0f, FORCE = 20, HOLD = 0.72f, CLOSE = 0.004f, STILL = 0.1f;
		for (size_t i = 0; i < count_; i++) {
			Card &card = cards_[i];
			const float to = i + 1 == count_ ? 1.0f : 0.0f;
			for (float left = seconds; left > 0.0001f; left -= STEP) {
				const float step = std::min(left, STEP);
				card.speed += ((to - card.share) * FORCE * FORCE - 2 * HOLD * FORCE * card.speed) * step;
				card.share += card.speed * step;
			}
			// What goes back stops there.
			if ((std::fabs(to - card.share) < CLOSE && std::fabs(card.speed) < STILL) || (to == 0 && card.share <= 0)) {
				card.share = to;
				card.speed = 0;
			}
		}
		const auto back = std::remove_if(cards_, cards_ + count_ - 1, [](const Card &card) { return card.share <= 0; });
		*back = cards_[count_ - 1];
		count_ = static_cast<size_t>(back - cards_) + 1;
	}

	// 0 in its place, 1 when it's the chosen one, and a little more on the way.
	float of(size_t card) const
	{
		for (size_t i = 0; i < count_; i++) {
			if (cards_[i].at == card)
				return std::max(0.0f, cards_[i].share);
		}
		return 0;
	}

	// Draws from one card to another, those that are closer over the rest and the chosen one over all.
	template <typename Draw> void each(size_t from, size_t to, Draw draw) const
	{
		const auto closer = [&](size_t card) { return std::any_of(cards_, cards_ + count_, [&](const Card &one) { return one.at == card; }); };
		for (size_t i = from; i < to; i++) {
			if (!closer(i))
				draw(i);
		}
		for (size_t i = 0; i < count_; i++) {
			if (cards_[i].at >= from && cards_[i].at < to)
				draw(cards_[i].at);
		}
	}

private:
	struct Card {
		size_t at = 0;
		float share = 0, speed = 0;
	};

	// It goes to the end. Without room for one more, the first to have been left is back at once.
	void choose(size_t chosen)
	{
		Card *const end = cards_ + count_, *const found = std::find_if(cards_, end, [&](const Card &card) { return card.at == chosen; });
		if (found != end) {
			std::rotate(found, found + 1, end);
			return;
		}
		if (count_ == KEPT)
			std::rotate(cards_, cards_ + 1, end);
		else
			count_++;
		cards_[count_ - 1] = { chosen, 0, 0 };
	}

	static constexpr size_t KEPT = 6;
	Card cards_[KEPT];
	size_t count_ = 0;
	int place_ = 0;
	uint32_t frame_ = 0;
};

} // namespace x360
