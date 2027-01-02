// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/sounds.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace x360 {
namespace {

// One of the layers of a sound: a pure tone, or noise with what's over a frequency taken from it.
struct Layer {
	float start, comes, dies;  // in seconds: when, how long it takes to come in, and to fall to a third
	float from, to;            // in hertz, what it slides between
	float volume, side = 0;    // from -1, the left, to 1
	bool noise = false;
};
constexpr float LASTS = 7; // times what it takes to fall to a third, when it's too faint to hear

// Moving is heard hundreds of times in a sitting, so in all styles it's the shortest and the faintest, it has no note to
// remember, and nothing is as high as what tires the ear. Choosing and going back have one, up and down.

// Soft: a fingertip on a padded surface.
constexpr Layer SOFT_MOVE[] = { { 0, 0.003f, 0.011f, 480, 350, 0.034f }, { 0, 0.001f, 0.004f, 1100, 900, 0.028f, 0, true } };
constexpr Layer SOFT_TAB[] = { { 0, 0.008f, 0.028f, 330, 415, 0.032f, -0.3f }, { 0.032f, 0.006f, 0.034f, 440, 494, 0.024f, 0.3f }, { 0, 0.020f, 0.026f, 500, 1300, 0.028f, 0, true } };
constexpr Layer SOFT_CHOOSE[] = { { 0, 0.003f, 0.036f, 392, 392, 0.044f, -0.15f }, { 0, 0.004f, 0.050f, 196, 196, 0.030f }, { 0.040f, 0.005f, 0.075f, 587.3f, 587.3f, 0.032f, 0.15f },
	{ 0, 0.001f, 0.004f, 1200, 900, 0.024f, 0, true } };
constexpr Layer SOFT_BACK[] = { { 0, 0.003f, 0.030f, 440, 392, 0.036f, 0.15f }, { 0.040f, 0.005f, 0.062f, 293.7f, 293.7f, 0.044f, -0.15f }, { 0, 0.001f, 0.004f, 900, 700, 0.022f, 0, true } };

// Tactile: a well made button, with almost no tone.
constexpr Layer TACTILE_MOVE[] = { { 0, 0.0008f, 0.0024f, 2200, 1400, 0.060f, 0, true }, { 0, 0.0015f, 0.007f, 300, 190, 0.042f } };
constexpr Layer TACTILE_TAB[] = { { 0, 0.0008f, 0.0024f, 1900, 1300, 0.050f, -0.4f, true }, { 0, 0.0015f, 0.008f, 260, 180, 0.040f, -0.4f }, { 0.048f, 0.0008f, 0.0026f, 2200, 1500, 0.050f, 0.4f, true },
	{ 0.048f, 0.0015f, 0.008f, 340, 230, 0.040f, 0.4f } };
constexpr Layer TACTILE_CHOOSE[] = { { 0, 0.0008f, 0.0030f, 2400, 1400, 0.080f, 0, true }, { 0, 0.0015f, 0.014f, 260, 160, 0.075f }, { 0.060f, 0.0010f, 0.0024f, 2600, 1800, 0.034f, 0, true },
	{ 0.060f, 0.0020f, 0.016f, 520, 430, 0.028f } };
constexpr Layer TACTILE_BACK[] = { { 0, 0.0010f, 0.0032f, 1500, 900, 0.080f, 0, true }, { 0, 0.0020f, 0.018f, 200, 125, 0.080f }, { 0, 0.0020f, 0.010f, 400, 260, 0.024f } };

// Deep: low and round, with just enough over it for a TV's small speakers.
constexpr Layer DEEP_MOVE[] = { { 0, 0.004f, 0.016f, 240, 170, 0.052f }, { 0, 0.003f, 0.009f, 480, 340, 0.018f } };
constexpr Layer DEEP_TAB[] = { { 0, 0.012f, 0.042f, 165, 247, 0.048f, -0.2f }, { 0, 0.012f, 0.036f, 330, 494, 0.018f, 0.2f }, { 0, 0.025f, 0.030f, 300, 800, 0.030f, 0, true } };
constexpr Layer DEEP_CHOOSE[] = { { 0, 0.005f, 0.065f, 196, 196, 0.052f }, { 0, 0.005f, 0.050f, 392, 392, 0.022f }, { 0.050f, 0.008f, 0.095f, 293.7f, 293.7f, 0.042f }, { 0.050f, 0.008f, 0.070f, 587.3f, 587.3f, 0.013f } };
constexpr Layer DEEP_BACK[] = { { 0, 0.005f, 0.055f, 220, 196, 0.050f }, { 0, 0.005f, 0.036f, 440, 392, 0.018f }, { 0.050f, 0.008f, 0.085f, 146.8f, 146.8f, 0.056f }, { 0.050f, 0.008f, 0.065f, 293.7f, 293.7f, 0.022f } };

std::span<const Layer> layers_of(Sound sound, SoundStyle style)
{
	if (sound == Sound::None || style == SoundStyle::Off)
		return {};
	static constexpr std::span<const Layer> ALL[][4] = { { SOFT_MOVE, SOFT_TAB, SOFT_CHOOSE, SOFT_BACK }, { TACTILE_MOVE, TACTILE_TAB, TACTILE_CHOOSE, TACTILE_BACK },
		{ DEEP_MOVE, DEEP_TAB, DEEP_CHOOSE, DEEP_BACK } };
	return ALL[static_cast<int>(style) - 1][static_cast<int>(sound) - 1];
}

// How much of each style goes to the room.
float room_of(SoundStyle style) { return style == SoundStyle::Tactile ? 0.03f : style == SoundStyle::Deep ? 0.10f : 0.08f; }

float end_of(const Layer &layer) { return layer.start + layer.comes + LASTS * layer.dies; }

// Comes in round and dies away, as a sudden start is a click.
float shape(const Layer &layer, float t)
{
	if (t < layer.comes)
		return 0.5f - 0.5f * std::cos(std::numbers::pi_v<float> * t / layer.comes);
	return std::exp(-(t - layer.comes) / layer.dies);
}

} // namespace

SoundMixer::SoundMixer()
{
	// In samples, with nothing in common so that no tone of the room's stands out. The right side's are a bit longer, which makes it wide.
	constexpr size_t LINES[] = { 1187, 1277, 1361, 1481 }, WIDER = 37, SPREAD[] = { 241, 269 };
	for (size_t side = 0; side < 2; side++) {
		for (size_t i = 0; i < std::size(LINES); i++)
			echoes_[side][i].line.resize(LINES[i] + side * WIDER);
		spread_[side].line.resize(SPREAD[side]);
	}
}

float SoundMixer::noise()
{
	random_ ^= random_ << 13;
	random_ ^= random_ >> 17;
	random_ ^= random_ << 5;
	return static_cast<float>(static_cast<int32_t>(random_)) / 2147483648.0f;
}

void SoundMixer::start(Sound sound, SoundStyle style)
{
	if (layers_of(sound, style).empty())
		return;
	// No two are quite the same, as with a real button, and a direction that's held down goes on fainter.
	constexpr float PITCH_VARIES = 0.035f, VOLUME_VARIES = 0.12f, FAINTER = 0.82f, FAINTEST = 0.35f;
	constexpr size_t HELD = RATE / 4;
	held_ = sound == Sound::Move && since_move_ < HELD ? std::max(FAINTEST, held_ * FAINTER) : 1;
	if (sound == Sound::Move)
		since_move_ = 0;
	const bool varies = sound == Sound::Move;
	voices_[next_] = { sound, style, 0, {}, varies ? 1 + PITCH_VARIES * noise() : 1, held_ * (varies ? 1 - VOLUME_VARIES * std::fabs(noise()) : 1) };
	next_ = (next_ + 1) % voices_.size();
	room_ = room_of(style);
	silent_ = 0;
}

bool SoundMixer::fill(std::span<float> left, std::span<float> right)
{
	constexpr float FEEDS = 0.72f, DULLS = 0.45f, SPREADS = 0.5f, FAINT = 0.00002f;
	constexpr size_t LONGEST = RATE / 8; // than any echo takes to come back
	std::fill(left.begin(), left.end(), 0.0f);
	std::fill(right.begin(), right.end(), 0.0f);
	since_move_ += left.size();
	bool any = false;
	for (Voice &voice : voices_) {
		const std::span<const Layer> layers = layers_of(voice.sound, voice.style);
		if (layers.empty())
			continue;
		any = true;
		float over = 0;
		size_t noises = 0;
		for (const Layer &layer : layers) {
			over = std::max(over, end_of(layer));
			float &smooth = voice.smooth[noises];
			noises += layer.noise;
			const float to_left = layer.volume * std::sqrt((1 - layer.side) / 2) * std::numbers::sqrt2_v<float>, to_right = layer.volume * std::sqrt((1 + layer.side) / 2) * std::numbers::sqrt2_v<float>;
			const float slides = layer.comes + 2 * layer.dies;
			for (size_t i = 0; i < left.size(); i++) {
				const float t = static_cast<float>(voice.at + i) / RATE - layer.start;
				if (t < 0 || t >= end_of(layer) - layer.start)
					continue;
				const float part = std::min(t / slides, 1.0f);
				float one;
				if (layer.noise) {
					const float hertz = layer.from + (layer.to - layer.from) * part;
					smooth += (noise() - smooth) * (1 - std::exp(-2 * std::numbers::pi_v<float> * hertz / RATE));
					one = smooth;
				} else {
					const float change = layer.to - layer.from;
					const float turns = voice.pitch * (t < slides ? layer.from * t + change * t * t / (2 * slides) : (layer.from + layer.to) / 2 * slides + layer.to * (t - slides));
					one = std::sin(2 * std::numbers::pi_v<float> * (turns - std::floor(turns)));
				}
				one *= shape(layer, t) * voice.volume;
				left[i] += one * to_left;
				right[i] += one * to_right;
			}
		}
		voice.at += left.size();
		if (static_cast<float>(voice.at) / RATE >= over)
			voice = {};
	}
	if (!any && silent_ > LONGEST)
		return false;
	// The room: echoes too close to be told apart.
	for (size_t side = 0; side < 2; side++) {
		const std::span<float> out = side ? right : left;
		for (size_t i = 0; i < out.size(); i++) {
			const float in = out[i] * room_;
			float wet = 0;
			for (Echo &echo : echoes_[side]) {
				float &slot = echo.line[echo.at];
				wet += slot;
				echo.dull += (slot - echo.dull) * (1 - DULLS);
				// What's too faint to hear is also slow to work with.
				if (std::fabs(echo.dull) < 1e-9f)
					echo.dull = 0;
				slot = in + echo.dull * FEEDS;
				echo.at = (echo.at + 1) % echo.line.size();
			}
			Echo &spread = spread_[side];
			float &slot = spread.line[spread.at];
			const float late = slot;
			slot = wet + late * SPREADS;
			if (std::fabs(slot) < 1e-9f)
				slot = 0;
			spread.at = (spread.at + 1) % spread.line.size();
			out[i] += late - wet * SPREADS;
			silent_ = std::fabs(out[i]) > FAINT ? 0 : silent_ + side;
		}
	}
	return true;
}

} // namespace x360
