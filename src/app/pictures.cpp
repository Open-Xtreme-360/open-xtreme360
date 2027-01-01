// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/launcher.h"

#include <algorithm>

#include "platform/xbox/avatar_shim.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/thread.h"

namespace x360 {
namespace {

constexpr size_t COVERS_MAX = 64, WIDE_MAX = 4; // 8 and 3 MB of the console's 512
constexpr uint32_t AVATAR_SIZE = 128;

} // namespace

// Asks for it the first time, so it shows some frames later.
std::optional<ImTextureRef> Launcher::art(const Game &game, Art kind)
{
	const auto [at, is_new] = art_[static_cast<int>(kind)].try_emplace(game.path);
	if (is_new && cover_loader_)
		cover_loader_->want(game, kind);
	CoverPicture &picture = at->second;
	picture.used = frame_;
	return picture.ready ? std::optional(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&picture.texture)))) : std::nullopt;
}

// As many as fit in a part of the frame.
void Launcher::take_covers()
{
	constexpr float ROOM_MS = 4;
	const Clock::time_point began = Clock::now();
	while (cover_loader_ && milliseconds_since(began) < ROOM_MS) {
		const auto loaded = cover_loader_->take();
		if (!loaded)
			return;
		take_cover(*loaded);
	}
}

// Takes the place of the one drawn longest ago.
void Launcher::take_cover(const Cover &loaded)
{
	// Past this many frames the GPU is done with a picture.
	constexpr uint32_t IDLE_FRAMES = 4;
	const bool wide = loaded.art == Art::Wide;
	log((wide ? "wide picture: " : "cover: ") + loaded.path + (loaded.levels.empty() ? ": none, " : ": ") + std::to_string(loaded.milliseconds) + " ms, at frame "
		+ std::to_string(frame_));
	std::map<std::string, CoverPicture> &pictures = art_[wide];
	const auto at = pictures.find(loaded.path);
	if (at == pictures.end() || loaded.levels.empty())
		return;
	const ArtSize size = size_of(loaded.art);
	const uint32_t width = static_cast<uint32_t>(size.width), levels = static_cast<uint32_t>(size.levels);
	XsdkTexture &texture = at->second.texture;
	const auto fill = [&] {
		for (uint32_t level = 0; level < levels; level++)
			xsdk_texture_upload(&texture, level, loaded.levels[level].data(), (width >> level) / 4 * 8);
	};
	// Its image changed since it was made ready.
	if (at->second.ready)
		return fill();
	if (static_cast<size_t>(std::count_if(pictures.begin(), pictures.end(), [](const auto &one) { return one.second.ready; })) >= (wide ? WIDE_MAX : COVERS_MAX)) {
		auto oldest = pictures.end();
		for (auto one = pictures.begin(); one != pictures.end(); ++one) {
			if (one->second.ready && one->second.used + IDLE_FRAMES < frame_ && (oldest == pictures.end() || one->second.used < oldest->second.used))
				oldest = one;
		}
		if (oldest == pictures.end())
			return;
		xsdk_texture_free(&oldest->second.texture);
		pictures.erase(oldest);
	}
	if (!NT_SUCCESS(xsdk_texture_create(&texture, XSDK_FORMAT_DXT1, width, static_cast<uint32_t>(size.height), levels, true)))
		return;
	fill();
	at->second.ready = true;
}

void Launcher::forget_cover(const std::string &path)
{
	for (auto &pictures : art_) {
		const auto at = pictures.find(path);
		if (at == pictures.end())
			continue;
		if (at->second.ready) {
			(void)xsdk_gpu_wait(xsdk_gpu_fence(), BEGIN_TIMEOUT_MS);
			xsdk_texture_free(&at->second.texture);
		}
		pictures.erase(at);
	}
}

// On a thread of its own, as it reads the console's files for a quarter of a second.
void Launcher::load_avatar()
{
	(void)xsdk_thread_move(AVATAR_THREAD);
	const Clock::time_point began = Clock::now();
	int result = XSDK_AVATAR_ERROR_NOT_FOUND;
	for (uint32_t user = 0; user < CONTROLLERS && result != XSDK_AVATAR_OK; user++)
		result = xsdk_avatar_load_profile(&new_avatar_, user);
	// Read here, as the thread that draws would stop for them.
	const XsdkAvatarAnimation *animation;
	if (result == XSDK_AVATAR_OK) {
		(void)xsdk_avatar_stock_animation(XSDK_AVATAR_ANIMATION_WAVE, &animation);
		(void)xsdk_avatar_stock_animation(XSDK_AVATAR_ANIMATION_STAND, &animation);
	}
	xsdk_log_write("avatar: result %d in %.0f ms", result, static_cast<double>(milliseconds_since(began)));
	if (result != XSDK_AVATAR_OK)
		new_avatar_ = nullptr;
	avatar_loaded_ = true;
}

// Back on the thread that draws.
void Launcher::take_avatar()
{
	avatar_thread_.join();
	xtreme360_avatar_load_end();
	if (avatar_) {
		// The last frames may still be drawing it.
		(void)xsdk_gpu_wait(xsdk_gpu_fence(), BEGIN_TIMEOUT_MS);
		xsdk_avatar_close(avatar_);
	}
	avatar_ = std::exchange(new_avatar_, nullptr);
	status_.has_avatar = false;
	if (!avatar_)
		return;
	if (!avatar_picture_.address
		&& !NT_SUCCESS(xsdk_texture_create(&avatar_picture_, XSDK_FORMAT_A8R8G8B8, AVATAR_SIZE, AVATAR_SIZE, 1, true))) {
		avatar_picture_ = {};
		xsdk_avatar_close(std::exchange(avatar_, nullptr));
		return;
	}
	if (xsdk_avatar_play(avatar_, XSDK_AVATAR_ANIMATION_WAVE, XSDK_AVATAR_ONCE) == XSDK_AVATAR_OK)
		wave_ = xsdk_avatar_player(avatar_)->current.animation;
	(void)xsdk_avatar_queue(avatar_, XSDK_AVATAR_ANIMATION_STAND, XSDK_AVATAR_LOOP);
	status_.avatar = ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&avatar_picture_)));
	status_.has_avatar = true;
}

// It waves only as it arrives, and the wave takes 300 KB. An animation freed like this reads as one never loaded, so the
// library loads it again when the next avatar waves.
void Launcher::free_wave()
{
	const XsdkAvatarPlayer &player = *xsdk_avatar_player(avatar_);
	for (const XsdkAvatarTrack &track : { player.previous, player.current, player.next }) {
		if (track.animation == wave_)
			return;
	}
	xsdk_avatar_animation_free(const_cast<XsdkAvatarAnimation *>(std::exchange(wave_, nullptr)));
}

// Head and shoulders, into a picture of their own, as at 1920x1080 the screen leaves eDRAM no room for depth.
void Launcher::draw_avatar()
{
	// The first copy is only for the clear after it: the screen's color was where the depth goes.
	xsdk_gpu_set_resolve_clears(true, true);
	xsdk_gpu_set_target(AVATAR_SIZE, AVATAR_SIZE);
	xsdk_gpu_resolve_texture(&avatar_picture_, 0);
	xsdk_gpu_set_target(AVATAR_SIZE, AVATAR_SIZE);
	const float eye[3] = { 0.0f, 1.3f, 2.6f }, target[3] = { 0.0f, 1.24f, 0.0f };
	float view_projection[16];
	xsdk_avatar_camera(view_projection, eye, target, 0.27f, 1.0f, 0.1f, 30.0f);
	XsdkDepthStencil setting = {};
	setting.depth_test = setting.depth_write = true;
	setting.depth_compare = XSDK_COMPARE_LESS_EQUAL;
	XsdkDepthStencilState depth;
	xsdk_gpu_depth_stencil_state(&depth, &setting);
	xsdk_gpu_set_depth_stencil(&depth);
	xsdk_avatar_update(avatar_, 1.0f / 60.0f);
	if (wave_)
		free_wave();
	xsdk_avatar_draw(avatar_, view_projection);
	xsdk_gpu_resolve_texture(&avatar_picture_, 0);
}

} // namespace x360
