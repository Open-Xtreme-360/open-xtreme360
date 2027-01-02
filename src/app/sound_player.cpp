// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/sound_player.h"

#include <array>

#include "xsdk/audio.h"
#include "xsdk/log.h"
#include "xsdk/thread.h"

namespace x360 {

SoundPlayer::SoundPlayer(uint32_t on_thread) : on_thread_(on_thread)
{
	constexpr uint32_t FRAMES_AHEAD = 6; // 32 ms from a press to its sound
	const NTSTATUS status = xsdk_audio_open(FRAMES_AHEAD);
	open_ = NT_SUCCESS(status);
	if (open_)
		thread_ = std::thread([this] { run(); });
	else
		xsdk_log_write("sounds: no audio: 0x%08X", static_cast<unsigned>(status));
}

SoundPlayer::~SoundPlayer()
{
	if (!open_)
		return;
	closing_ = true;
	thread_.join();
	XsdkAudioStats stats = {};
	xsdk_audio_stats(&stats);
	(void)xsdk_audio_close();
	xsdk_log_write("sounds: %u frames, %u silent, at least %u ahead", static_cast<unsigned>(stats.played), static_cast<unsigned>(stats.silent), static_cast<unsigned>(stats.fewest_queued));
}

void SoundPlayer::run()
{
	constexpr uint32_t WAIT_MS = 100;
	(void)xsdk_thread_move(on_thread_);
	SoundMixer mixer;
	std::array<std::array<float, XSDK_AUDIO_FRAME_SAMPLES>, 2> sides;
	while (!closing_) {
		float *frame;
		const NTSTATUS status = xsdk_audio_next_frame(WAIT_MS, &frame);
		if (status == STATUS_IO_TIMEOUT)
			continue;
		if (status != STATUS_SUCCESS)
			return;
		const uint32_t asked = asked_.exchange(0, std::memory_order_acquire);
		for (const Sound sound : { Sound::Move, Sound::Tab, Sound::Choose, Sound::Back }) {
			if (asked & 1u << static_cast<unsigned>(sound))
				mixer.start(sound, style_.load(std::memory_order_relaxed));
		}
		(void)mixer.fill(sides[0], sides[1]);
		volatile float *const out = frame;
		for (size_t channel = 0; channel < XSDK_AUDIO_CHANNELS; channel++) {
			const float *const side = channel == XSDK_AUDIO_FRONT_LEFT ? sides[0].data() : channel == XSDK_AUDIO_FRONT_RIGHT ? sides[1].data() : nullptr;
			for (size_t i = 0; i < XSDK_AUDIO_FRAME_SAMPLES; i++)
				out[channel * XSDK_AUDIO_FRAME_SAMPLES + i] = side ? side[i] : 0.0f;
		}
		xsdk_audio_queue_frame();
	}
}

} // namespace x360
