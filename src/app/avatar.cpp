// SPDX-License-Identifier: GPL-3.0-or-later
// The avatar in the menu: a picture, drawn once and kept in a file with the look it was drawn from. The library that
// draws it loads megabytes, so it's only for a look that's new.
#include "app/launcher.h"

#include <cstring>
#include <thread>

#include "core/file.h"
#include "core/picture.h"
#include "platform/xbox/avatar_shim.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"

extern "C" uint32_t XamAvatarGetManifestLocalUser(uint32_t user, void *look, void *overlapped);

namespace x360 {
namespace {

// Raise the last character if the picture is drawn in another way.
constexpr char AVATAR_FILE[] = "game:/avatar.bin", MARK[] = "XAV1";
constexpr size_t LOOK_BYTES = 1000;
constexpr uint32_t SIDE = 128, DRAWN = 2 * SIDE;
constexpr size_t PIXEL_BYTES = size_t{ SIDE } * SIDE * 4;

} // namespace

void Launcher::CloseAvatar::operator()(XsdkAvatar *avatar) const { xsdk_avatar_close(avatar); }

// Once a frame. One at a time: looked for, drawn if it's new, then made small and saved.
void Launcher::watch_avatar()
{
	if (avatar_wanted_ && !avatar_busy_) {
		avatar_wanted_ = false;
		avatar_busy_ = true;
		xtreme360_avatar_load_begin();
		worker_->post([brought = brought_, user = avatar_user_] { brought->avatar.put(find_avatar(user)); });
	}
	if (drawn_avatar_ && xsdk_gpu_fence_done(drawn_avatar_->fence)) {
		worker_->post([brought = brought_, drawn = drawn_avatar_] { brought->avatar.put(keep_avatar(*drawn)); });
		drawn_avatar_.reset();
	}
	auto found = brought_->avatar.take();
	if (!found)
		return;
	xtreme360_avatar_load_end();
	if (found->model && (drawn_avatar_ = draw_avatar(std::move(*found))))
		return;
	avatar_busy_ = false;
	// Someone else's by now.
	if (avatar_wanted_)
		return;
	status_.avatar.reset();
	if (found->pixels.size() != PIXEL_BYTES)
		return;
	if (!avatar_picture_.address && !NT_SUCCESS(xsdk_texture_create(&avatar_picture_, XSDK_FORMAT_A8R8G8B8, SIDE, SIDE, 1, true))) {
		avatar_picture_ = {};
		return;
	}
	xsdk_texture_upload(&avatar_picture_, 0, found->pixels.data(), SIDE * 4);
	status_.avatar = ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&avatar_picture_)));
}

// On the disk's thread.
Launcher::FoundAvatar Launcher::find_avatar(uint32_t user)
{
	FoundAvatar found;
	std::string look(LOOK_BYTES, '\0');
	if (const uint32_t result = XamAvatarGetManifestLocalUser(user, look.data(), nullptr); result != ERROR_SUCCESS) {
		xsdk_log_write("avatar: none, 0x%08X", static_cast<unsigned>(result));
		return found;
	}
	found.look = MARK + look;
	const std::string kept = load_file(AVATAR_FILE, found.look.size() + PIXEL_BYTES);
	if (kept.size() == found.look.size() + PIXEL_BYTES && kept.starts_with(found.look)) {
		found.pixels = kept.substr(found.look.size());
		xsdk_log_write("avatar: as it was");
		return found;
	}
	const Clock::time_point began = Clock::now();
	XsdkAvatar *model = nullptr;
	const int result = xsdk_avatar_load_profile(&model, user);
	if (result == XSDK_AVATAR_OK) {
		found.model.reset(model);
		// Read here, as the thread that draws would stop for it.
		const XsdkAvatarAnimation *animation;
		(void)xsdk_avatar_stock_animation(XSDK_AVATAR_ANIMATION_STAND, &animation);
	}
	xsdk_log_write("avatar: a new look, result %d in %.0f ms", result, static_cast<double>(milliseconds_since(began)));
	return found;
}

// Head and shoulders, on a transparent background. Nothing if there's no memory for it.
std::shared_ptr<Launcher::DrawnAvatar> Launcher::draw_avatar(FoundAvatar found)
{
	auto drawn = std::make_shared<DrawnAvatar>();
	if (!NT_SUCCESS(xsdk_texture_create(&drawn->picture, XSDK_FORMAT_A8R8G8B8, DRAWN, DRAWN, 1, true))) {
		drawn->picture = {};
		return nullptr;
	}
	drawn->look = std::move(found.look);
	drawn->model = std::move(found.model);
	XsdkAvatar *const avatar = drawn->model.get();
	(void)xsdk_avatar_play(avatar, XSDK_AVATAR_ANIMATION_STAND, XSDK_AVATAR_LOOP);
	// The first copy is only for the clear after it: the screen's color was where the depth goes.
	xsdk_gpu_set_resolve_clears(true, true);
	xsdk_gpu_set_target(DRAWN, DRAWN);
	xsdk_gpu_resolve_texture(&drawn->picture, 0);
	xsdk_gpu_set_target(DRAWN, DRAWN);
	const float eye[3] = { 0.0f, 1.3f, 2.6f }, target[3] = { 0.0f, 1.24f, 0.0f };
	float view_projection[16];
	xsdk_avatar_camera(view_projection, eye, target, 0.27f, 1.0f, 0.1f, 30.0f);
	XsdkDepthStencil setting = {};
	setting.depth_test = setting.depth_write = true;
	setting.depth_compare = XSDK_COMPARE_LESS_EQUAL;
	XsdkDepthStencilState depth;
	xsdk_gpu_depth_stencil_state(&depth, &setting);
	xsdk_gpu_set_depth_stencil(&depth);
	xsdk_avatar_update(avatar, 1.0f / 60.0f);
	xsdk_avatar_draw(avatar, view_projection);
	xsdk_gpu_resolve_texture(&drawn->picture, 0);
	drawn->fence = xsdk_gpu_fence();
	return drawn;
}

// On the disk's thread, once the GPU is done with it.
Launcher::FoundAvatar Launcher::keep_avatar(DrawnAvatar &drawn)
{
	drawn.model.reset();
	Image image{ static_cast<int>(DRAWN), static_cast<int>(DRAWN), std::vector<uint32_t>(size_t{ DRAWN } * DRAWN) };
	xsdk_texture_download_rows(&drawn.picture, 0, 0, DRAWN, image.pixels.data(), DRAWN * 4);
	image = half_of(image);
	FoundAvatar found;
	found.pixels.assign(reinterpret_cast<const char *>(image.pixels.data()), PIXEL_BYTES);
	(void)save_file(AVATAR_FILE, drawn.look + found.pixels);
	return found;
}

} // namespace x360
