// SPDX-License-Identifier: GPL-3.0-or-later
// A box that goes after another as if it were elastic: the side in front leaves first, and all go a little past.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ui/layout.h"
#include "ui/motion.h"

namespace x360 {

class Elastic {
public:
	// Once a frame. At once to where it's going if that's in another place, or if it wasn't drawn in the last frame.
	const Box &follow(const Box &target, int place, uint32_t frame, float seconds)
	{
		const bool stays = drawn_ && !still && place == place_ && frame == frame_ + 1;
		place_ = place;
		frame_ = frame;
		drawn_ = true;
		if (!stays) {
			box_ = target;
			speed_ = {};
			return box_;
		}
		constexpr float STEP = 1 / 120.0f;
		for (float left = seconds; left > 0.0001f; left -= STEP) {
			const float step = std::min(left, STEP);
			along(box_.x, box_.w, speed_.x, speed_.w, target.x, target.w, step);
			along(box_.y, box_.h, speed_.y, speed_.h, target.y, target.h, step);
		}
		return box_;
	}

private:
	// From its two sides, near and far, each with a speed of its own.
	static void along(float &at, float &size, float &near_speed, float &far_speed, float target, float target_size, float step)
	{
		constexpr float FAST = 34, SLOW = 23, HOLD = 0.62f, CLOSE = 0.15f, STILL = 4, SMALLEST = 4;
		float near = at, far = at + size;
		const bool forward = target + target_size / 2 > at + size / 2;
		const auto pull = [step](float &side, float &speed, float to, float force) {
			speed += ((to - side) * force * force - 2 * HOLD * force * speed) * step;
			side += speed * step;
			if (std::fabs(to - side) < CLOSE && std::fabs(speed) < STILL) {
				side = to;
				speed = 0;
			}
		};
		pull(near, near_speed, target, forward ? SLOW : FAST);
		pull(far, far_speed, target + target_size, forward ? FAST : SLOW);
		at = near;
		size = std::max(SMALLEST, far - near);
	}

	Box box_, speed_; // the width's and the height's are the far sides'
	int place_ = 0;
	uint32_t frame_ = 0;
	bool drawn_ = false;
};

} // namespace x360
