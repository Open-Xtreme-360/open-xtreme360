// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/cover_address.h"
#include "core/library.h"
#include "core/ready_picture.h"
#include "services/http.h"

namespace x360 {

// The name of a game's own image in the covers folder, without the extension: its title ID where that tells it apart.
std::string cover_name(const Game &game);
// Its name where others keep covers too: its title ID, or a ROM's without the extension. Empty if it has neither.
std::string shared_cover_name(const Game &game);
// The images a person may choose from, in the folders given and not inside theirs.
std::vector<std::string> list_images(const std::vector<std::string> &folders);
// Puts an image in the covers folder as the game's own, in place of any other; none if image is empty.
bool set_cover(const std::string &covers_folder, const Game &game, const std::string &image);

struct Cover {
	std::string path; // the game's
	Art art = Art::Cover;
	Levels levels; // empty if it has none
	Image blur = {}; // of it, as blurred() makes it
	int milliseconds = 0; // what it took
	bool dropped = false; // so many came after it that it wasn't looked for: to ask for again if it's in sight
};

// Finds and prepares covers on a thread of its own, the last asked for first, as that's what is on the screen. What
// no disk has is looked for once in the user's own addresses, after everything else, and kept in the covers folder.
// Each is made once, and kept in its ready folder as the console draws it. One that's ready comes at once, and again if its
// image turns out to have changed.
class CoverLoader {
public:
	explicit CoverLoader(std::string covers_folder, void (*on_start)() = nullptr, Fetch fetch = nullptr, std::vector<std::string> addresses = {},
		void (*on_start_online)() = nullptr);
	~CoverLoader();
	CoverLoader(const CoverLoader &) = delete;
	CoverLoader &operator=(const CoverLoader &) = delete;

	void want(const Game &game, Art art = Art::Cover);
	// Other addresses. What wasn't found before may be there.
	void look_in(std::vector<std::string> addresses);
	// The addresses of the servers that games which aren't here come from, by their numbers. What wasn't found is looked for
	// again, as what's told of a game may be new.
	void set_servers(std::vector<std::string> servers);
	// Sees whether each address gives covers, with some of these games and some that most collections have.
	void try_addresses(const std::vector<Game> &games);
	// One that was tried, and how it did.
	std::optional<std::pair<std::string, CoversState>> take_tried();
	// Any other picture from the internet, as a square. Nothing comes if it can't be had.
	void bring(std::string url, int side);
	std::optional<Image> take_brought();
	// The network's there. Until then nothing is looked for on it.
	void go_online();
	// Makes the covers that were never shown, on another thread that goes once it's done. games is the whole library: what's
	// ready for others is removed.
	void prepare_ahead(const std::vector<Game> &games, void (*on_start)() = nullptr);
	// Nothing for a while doesn't mean there won't be one, as the network's come later.
	std::optional<Cover> take();

private:
	struct Wanted {
		Game game;
		Art art;
		int tries = 0; // on the network
	};
	void run(void (*on_start)());
	// What the network takes long to bring never holds what's on the drive.
	void run_online(void (*on_start)());
	// Levels that were just made also have where to be kept.
	struct Made {
		Levels levels;
		std::string ready;
		uint64_t mark = 0;
	};
	// shown is the mark of the one that was ready. Nothing if it's still good.
	std::optional<Made> from_disk(const Game &game, Art art, bool icon, uint64_t shown) const;
	std::optional<Made> prepare(const Wanted &wanted, const std::vector<std::string> &addresses, bool online, uint64_t shown);
	void hand_over(const Wanted &wanted, Levels levels, std::chrono::steady_clock::time_point began);
	std::optional<Made> prepare_offered(const Wanted &wanted, const std::vector<std::string> &addresses, bool online);
	void keep_offered(const Wanted &wanted, const Levels &levels);
	void look_later(const Wanted &wanted);
	void look_again(Wanted wanted);
	void finish(const Wanted &wanted, const std::vector<std::string> &addresses, bool online, uint64_t shown, std::chrono::steady_clock::time_point began);
	void keep(const Made &made, Art art);
	void run_ahead();
	enum class Found { Image, Nowhere, NoAnswer, Unclear };
	Found look_online(const std::vector<std::string> &addresses, const Game &game, Art art, std::string &image) const;
	HttpAnswer fetch_image(const std::string &url) const;
	CoversState try_address(const std::string &address, const std::vector<Game> &games) const;
	void forget_missing() const;

	const std::string folder_;
	const Fetch fetch_;
	std::mutex mutex_;
	std::condition_variable wake_, wake_online_;
	std::vector<std::string> addresses_;
	std::vector<std::string> servers_;
	bool forget_ = false;
	uint32_t lists_ = 0; // how many lists of addresses there were: what an old one didn't have says nothing of the new
	std::set<std::string> nowhere_; // what no address has, of games that aren't here
	size_t offered_kept_ = SIZE_MAX; // how many of those have one ready, once it's known; only for the network's thread
	std::vector<std::string> to_try_;
	std::vector<Game> try_with_;
	std::vector<std::pair<std::string, CoversState>> tried_;
	std::pair<std::string, int> to_bring_; // and its side
	std::optional<Image> brought_;
	std::vector<Wanted> wanted_, wanted_online_;
	std::vector<std::pair<Wanted, uint64_t>> to_check_; // only for its thread
	std::chrono::steady_clock::time_point online_from_ = std::chrono::steady_clock::time_point::max();
	std::vector<Cover> ready_;
	std::atomic<bool> any_ready_ = false, any_tried_ = false, any_brought_ = false;
	std::atomic<bool> stop_ = false;
	std::mutex keeping_;
	std::vector<std::pair<std::string, Game>> ahead_; // by their names in the covers folder
	bool ahead_runs_ = false;
	std::thread ahead_thread_;
	std::thread thread_, online_thread_; // last, as they use all of the above
};

} // namespace x360
