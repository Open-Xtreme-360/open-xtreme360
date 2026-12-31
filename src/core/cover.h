// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/bytes.h"
#include "core/library.h"
#include "services/http.h"

namespace x360 {

enum class Art { Cover, Wide }; // three by four, or sixteen by nine

// The size of the first level, which each of the others halves.
struct ArtSize {
	int width, height, levels;
};
constexpr ArtSize size_of(Art art) { return art == Art::Cover ? ArtSize{ 384, 512, 5 } : ArtSize{ 1280, 720, 3 }; }

struct Image {
	int width = 0, height = 0;
	std::vector<uint32_t> pixels; // 0xAARRGGBB
};

// Where games' art comes from, by title ID: only that ID is sent.
struct ArtSource {
	Fetch fetch; // for XboxUnity's covers, scans of the whole box that people send in; none without it
	// The console's store, which has a smaller cover and is the only one with a wide picture.
	std::string host = "download.xbox.com"; // empty to not look
	uint16_t port = 80;
};

// The best of XboxUnity's list of a game's covers: an official one, then the best rated. Empty if there's none.
std::string best_cover(std::string_view json);
// Cuts a PNG or JPEG to sixteen by nine.
std::optional<Image> make_wide(Bytes file);
// A PNG or JPEG as a cover: one that's nearly the shape is cut to fit, a whole box's wrap gives its front, and an icon
// goes on a background of its own color. Nothing if it can't be read or is unreasonably large.
// banner is how much of the top, from 0 to 1, is the box's banner, to leave out.
std::optional<Image> make_cover(Bytes file, float banner = 0);
// DXT1's words, 4 for each block of 4 by 4 pixels, for the image and each half of it.
std::vector<std::vector<uint16_t>> compress(const Image &image, int levels);

// The name of a game's own image in the covers folder, without the extension: its title ID where that tells it apart.
std::string cover_name(const Game &game);
// The images a person may choose from, in the folders given and not inside theirs.
std::vector<std::string> list_images(const std::vector<std::string> &folders);
// Puts an image in the covers folder as the game's own, in place of any other; none if image is empty.
bool set_cover(const std::string &covers_folder, const Game &game, const std::string &image);

struct Cover {
	std::string path; // the game's
	Art art = Art::Cover;
	std::vector<std::vector<uint16_t>> levels; // empty if it has none
	int milliseconds = 0; // what it took
};

// Finds and prepares covers on a thread of its own, the last asked for first, as that's what is on the screen. What
// no disk has is looked for on the network once, after everything else, and kept in the covers folder.
class CoverLoader {
public:
	explicit CoverLoader(std::string covers_folder, void (*on_start)() = nullptr, ArtSource source = {});
	~CoverLoader();
	CoverLoader(const CoverLoader &) = delete;
	CoverLoader &operator=(const CoverLoader &) = delete;

	void want(const Game &game, Art art = Art::Cover);
	// The network's there. Until then nothing is looked for on it.
	void go_online();
	// Nothing for a while doesn't mean there won't be one, as the network's come later.
	std::optional<Cover> take();

private:
	struct Wanted {
		Game game;
		Art art;
		int tries = 0; // on the network
	};
	void run(void (*on_start)());
	Cover prepare(const Wanted &wanted, bool online);
	HttpAnswer unity_cover(const std::string &id) const;

	const std::string folder_;
	const ArtSource source_;
	std::mutex mutex_;
	std::condition_variable wake_;
	std::vector<Wanted> wanted_, wanted_online_;
	std::chrono::steady_clock::time_point online_from_ = std::chrono::steady_clock::time_point::max();
	std::vector<Cover> ready_;
	std::atomic<bool> any_ready_ = false;
	std::atomic<bool> stop_ = false;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
