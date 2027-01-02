// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/launcher.h"

#include <algorithm>

#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/thread.h"

namespace x360 {
namespace {

constexpr size_t COVERS_MAX = 64, WIDE_MAX = 4; // 8 and 3 MB of the console's 512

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

// The wide one's, or the cover's if there's none.
std::optional<ImTextureRef> Launcher::blurred_art(const Game &game)
{
	for (const Art kind : { Art::Wide, Art::Cover }) {
		if (!art(game, kind))
			continue;
		if (CoverPicture &picture = art_[static_cast<int>(kind)][game.path]; picture.has_blur)
			return ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&picture.blur)));
	}
	return std::nullopt;
}

void Launcher::free_picture(CoverPicture &picture)
{
	xsdk_texture_free(&picture.texture);
	if (picture.has_blur)
		xsdk_texture_free(&picture.blur);
}

void Launcher::take_author()
{
	const auto image = cover_loader_ ? cover_loader_->take_brought() : std::nullopt;
	const uint32_t side = image ? static_cast<uint32_t>(image->width) : 0;
	if (!image || status_.author || !NT_SUCCESS(xsdk_texture_create(&author_picture_, XSDK_FORMAT_A8R8G8B8, side, side, 1, true)))
		return;
	xsdk_texture_upload(&author_picture_, 0, image->pixels.data(), side * 4);
	status_.author = ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&author_picture_)));
}

void Launcher::take_free_games()
{
	const auto image = brought_->free_games.take();
	if (!image)
		return;
	const auto width = static_cast<uint32_t>(image->width), height = static_cast<uint32_t>(image->height);
	if (status_.free_games || !NT_SUCCESS(xsdk_texture_create(&free_games_picture_, XSDK_FORMAT_A8R8G8B8, width, height, 1, true)))
		return;
	xsdk_texture_upload(&free_games_picture_, 0, image->pixels.data(), width * 4);
	status_.free_games = ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&free_games_picture_)));
}

// As many as fit in a part of the frame.
void Launcher::take_covers()
{
	take_author();
	take_free_games();
	constexpr float ROOM_MS = 4;
	const Clock::time_point began = Clock::now();
	while (const auto tried = cover_loader_ ? cover_loader_->take_tried() : std::nullopt) {
		log("covers: " + shown_url(tried->first) + (tried->second == CoversState::Works ? ": works" : tried->second == CoversState::Empty ? ": answers, with no covers" : ": no answer"));
		const std::vector<std::string> &covers = interface_.settings().covers;
		const auto place = std::find(covers.begin(), covers.end(), tried->first) - covers.begin() + 1;
		tell("Covers address " + std::to_string(place), tried->second == CoversState::Works ? "works" : tried->second == CoversState::Empty ? "answers, with no covers" : "doesn't answer");
		interface_.set_covers_state(tried->first, tried->second);
	}
	// Those that have none, and haven't been in sight for a while.
	constexpr size_t KNOWN_MAX = 512;
	for (auto &pictures : art_) {
		if (pictures.size() > KNOWN_MAX)
			std::erase_if(pictures, [&](const auto &one) { return !one.second.ready && one.second.used + 60 < frame_; });
	}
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
	if (loaded.dropped) {
		std::erase_if(art_[wide], [&](const auto &one) { return one.first == loaded.path && !one.second.ready; });
		return;
	}
	// There may be thousands of a server's.
	if (!loaded.path.starts_with("server:"))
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
		const Image &blur = loaded.blur;
		const uint32_t across = static_cast<uint32_t>(blur.width);
		CoverPicture &picture = at->second;
		if (!picture.has_blur && !blur.pixels.empty())
			picture.has_blur = NT_SUCCESS(xsdk_texture_create(&picture.blur, XSDK_FORMAT_A8R8G8B8, across, static_cast<uint32_t>(blur.height), 1, true));
		if (picture.has_blur && !blur.pixels.empty())
			xsdk_texture_upload(&picture.blur, 0, blur.pixels.data(), across * 4);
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
		if (oldest == pictures.end()) {
			pictures.erase(at); // to ask for it again
			return;
		}
		free_picture(oldest->second);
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
			free_picture(at->second);
		}
		pictures.erase(at);
	}
}

} // namespace x360
