// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace x360 {

// What the screens play as they're used, and what it sounds like. All of it is made here, so there are no files.
enum class Sound { None, Move, Tab, Choose, Back };
enum class SoundStyle { Off, Soft, Tactile, Deep };
constexpr int SOUND_STYLES = 4;

class SoundMixer {
public:
	static constexpr int RATE = 48000;

	SoundMixer();
	void start(Sound sound, SoundStyle style);
	// The next samples of all that's playing, in the room it's in, from -1 to 1. False if it's silence.
	bool fill(std::span<float> left, std::span<float> right);

private:
	struct Voice {
		Sound sound = Sound::None;
		SoundStyle style = SoundStyle::Off;
		size_t at = 0;         // in samples
		float smooth[2] = {};  // the noise's filter
		float pitch = 1, volume = 1;
	};
	// A delay that feeds itself, and grows duller each time around.
	struct Echo {
		std::vector<float> line;
		size_t at = 0;
		float dull = 0;
	};
	float noise();

	std::array<Voice, 4> voices_ = {};
	size_t next_ = 0;
	size_t since_move_ = RATE; // in samples
	float held_ = 1;           // how loud, of a direction that's held down
	std::array<std::array<Echo, 4>, 2> echoes_; // a side's
	std::array<Echo, 2> spread_;
	float room_ = 0;     // how much of it goes there
	size_t silent_ = 0;  // samples since the last that could be heard
	uint32_t random_ = 1;
};

} // namespace x360
