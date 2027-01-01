// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/cover.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <sys/stat.h>

#include "core/cover_address.h"
#include "core/file.h"
#include "core/files.h"
#include "core/game_server.h"
#include "core/package.h"

namespace x360 {
namespace {

constexpr size_t FILE_BYTES_MAX = 8 << 20;
constexpr size_t IMAGES_MAX = 200, AHEAD_MAX = 300; // 40 MB of ready covers
constexpr const char *EXTENSIONS[] = { ".png", ".jpg", ".jpeg" };

bool is_image(const std::string &name)
{
	std::string low = name;
	std::transform(low.begin(), low.end(), low.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
	return !low.starts_with('.') && std::any_of(std::begin(EXTENSIONS), std::end(EXTENSIONS), [&](const char *end) { return low.ends_with(end); });
}

std::string folder_of(const std::string &path) { return path.substr(0, path.rfind('/') + 1); }

// Without a word in the console's log about each place where there's none.
bool is_there(const std::string &path)
{
	struct stat info;
	return stat(path.c_str(), &info) == 0;
}

std::string load_image(const std::string &path) { return is_there(path) ? load_file(path, FILE_BYTES_MAX) : ""; }

Bytes bytes_of(const std::string &file) { return Bytes(reinterpret_cast<const uint8_t *>(file.data()), file.size()); }

std::optional<Image> make(Art art, const std::string &file)
{
	if (file.empty())
		return std::nullopt;
	return art == Art::Cover ? make_cover(bytes_of(file)) : make_wide(bytes_of(file));
}

// The network's, kept as it came. An empty file says that there's none, so it isn't asked for again.
std::string kept_name(const std::string &covers_folder, const Game &game, Art art)
{
	return join_path(covers_folder, cover_name(game)) + (art == Art::Cover ? ".web" : ".wide");
}

std::string ready_folder(const std::string &covers_folder) { return join_path(covers_folder, "ready"); }

std::string ready_name(const std::string &covers_folder, const Game &game, Art art)
{
	return join_path(ready_folder(covers_folder), cover_name(game)) + (art == Art::Cover ? ".cover" : ".wide");
}

// Where a game's picture may be, the first being the one that counts.
std::vector<std::string> places_of(const std::string &covers_folder, const Game &game, Art art)
{
	std::vector<std::string> places;
	const std::string own = join_path(covers_folder, cover_name(game)) + (art == Art::Cover ? "" : "-wide");
	for (const char *const extension : EXTENSIONS)
		places.push_back(own + extension);
	for (const char *const extension : EXTENSIONS) {
		if (game.kind == GameKind::Folder)
			places.push_back(folder_of(game.path) + (art == Art::Cover ? "cover" : "background") + extension);
	}
	if (game.title_id) {
		// Aurora's: in the covers folder, or brought by an app.
		char name[24];
		snprintf(name, sizeof name, "%s%08X.asset", art == Art::Cover ? "GC" : "BK", static_cast<unsigned>(game.title_id));
		places.push_back(join_path(covers_folder, name));
		if (game.kind == GameKind::Folder)
			places.push_back(folder_of(game.path) + "aurora-art/" + name);
	}
	places.push_back(kept_name(covers_folder, game, art));
	return places;
}

// The last resort, as it's 64 pixels wide.
std::optional<Image> package_icon(const Game &game)
{
	if (game.kind != GameKind::GameOnDemand && game.kind != GameKind::Arcade)
		return std::nullopt;
	std::vector<uint8_t> header(PACKAGE_HEADER_BYTES);
	const std::unique_ptr<FILE, int (*)(FILE *)> file(fopen(game.path.c_str(), "rb"), fclose);
	if (!file)
		return std::nullopt;
	header.resize(fread(header.data(), 1, header.size(), file.get()));
	const auto package = read_package(header);
	return package && !package->thumbnail.empty() ? make_cover(package->thumbnail) : std::nullopt;
}

bool has_own_id(const Game &game)
{
	// Homebrew often has no title ID, or shares one of these with others.
	constexpr uint32_t SHARED = 0xF0000000;
	return game.title_id && game.title_id < SHARED;
}

} // namespace

std::string cover_name(const Game &game)
{
	char name[16];
	if (has_own_id(game)) {
		snprintf(name, sizeof name, "%08X", static_cast<unsigned>(game.title_id));
		return name;
	}
	uint32_t hash = 2166136261;
	for (const char c : game.path)
		hash = (hash ^ static_cast<uint8_t>(c)) * 16777619;
	snprintf(name, sizeof name, "app-%08X", static_cast<unsigned>(hash));
	return name;
}

std::string shared_cover_name(const Game &game)
{
	if (has_own_id(game))
		return cover_name(game);
	if (game.kind != GameKind::Rom)
		return {};
	const std::string file = game.path.substr(game.path.rfind('/') + 1);
	return file.substr(0, file.rfind('.'));
}

std::vector<std::string> list_images(const std::vector<std::string> &folders)
{
	std::vector<std::string> images;
	for (const std::string &folder : folders) {
		for (const FileEntry &entry : list_entries(folder)) {
			if (!entry.folder && is_image(entry.name) && images.size() < IMAGES_MAX)
				images.push_back(join_path(folder, entry.name));
		}
	}
	return images;
}

bool set_cover(const std::string &covers_folder, const Game &game, const std::string &image)
{
	const std::string own = join_path(covers_folder, cover_name(game));
	std::string file;
	if (!image.empty()) {
		file = load_file(image, FILE_BYTES_MAX);
		if (!make(Art::Cover, file))
			return false;
	}
	for (const char *const extension : EXTENSIONS)
		(void)remove((own + extension).c_str());
	(void)remove(ready_name(covers_folder, game, Art::Cover).c_str());
	if (image.empty()) {
		// Worth asking the network again.
		for (const Art art : { Art::Cover, Art::Wide }) {
			if (const std::string kept = kept_name(covers_folder, game, art); load_file(kept, FILE_BYTES_MAX).empty())
				(void)remove(kept.c_str());
		}
	}
	// The content says what it is, not the extension.
	return image.empty() || save_file(own + ".png", file).saved;
}

CoverLoader::CoverLoader(std::string covers_folder, void (*on_start)(), Fetch fetch, std::vector<std::string> addresses)
	: folder_(std::move(covers_folder)), fetch_(std::move(fetch)), addresses_(std::move(addresses)), thread_([this, on_start] { run(on_start); })
{
}

CoverLoader::~CoverLoader()
{
	{
		const std::lock_guard lock(mutex_);
		stop_ = true;
	}
	wake_.notify_one();
	thread_.join();
	if (ahead_thread_.joinable())
		ahead_thread_.join();
}

void CoverLoader::prepare_ahead(const std::vector<Game> &games, void (*on_start)())
{
	const std::lock_guard lock(mutex_);
	ahead_.clear();
	for (const Game &game : games)
		ahead_.emplace_back(cover_name(game), game);
	if (ahead_runs_ || ahead_.empty())
		return;
	if (ahead_thread_.joinable())
		ahead_thread_.join();
	ahead_runs_ = true;
	ahead_thread_ = std::thread([this, on_start] {
		if (on_start)
			on_start();
		run_ahead();
	});
}

void CoverLoader::run_ahead()
{
	std::unique_lock lock(mutex_);
	while (!stop_ && !ahead_.empty()) {
		const auto games = std::exchange(ahead_, {});
		lock.unlock();
		std::set<std::string> known, ready;
		for (const auto &[name, game] : games)
			known.insert(name);
		const std::string folder = ready_folder(folder_);
		if (is_there(folder)) {
			for (const FileEntry &entry : list_entries(folder)) {
				const std::string name = entry.name.substr(0, entry.name.find('.'));
				if (!known.contains(name))
					(void)remove(join_path(folder, entry.name).c_str());
				else if (entry.name == name + ".cover")
					ready.insert(name);
			}
		}
		for (const auto &[name, game] : games) {
			if (stop_ || ready.size() >= AHEAD_MAX)
				break;
			if (!ready.insert(name).second || is_there(ready_name(folder_, game, Art::Cover)))
				continue;
			if (const auto made = from_disk(game, Art::Cover, true, 0))
				keep(*made, Art::Cover);
		}
		lock.lock();
	}
	ahead_runs_ = false;
}

void CoverLoader::look_in(std::vector<std::string> addresses)
{
	{
		const std::lock_guard lock(mutex_);
		addresses_ = std::move(addresses);
		forget_ = true;
	}
	wake_.notify_one();
}

void CoverLoader::try_addresses(const std::vector<Game> &games)
{
	constexpr size_t OF_EACH = 2;
	std::vector<Game> some;
	size_t roms = 0, others = 0;
	for (const Game &game : games) {
		if (!shared_cover_name(game).empty() && (game.kind == GameKind::Rom ? roms : others)++ < OF_EACH)
			some.push_back(game);
	}
	{
		const std::lock_guard lock(mutex_);
		to_try_ = addresses_;
		try_with_ = std::move(some);
	}
	wake_.notify_one();
}

std::optional<std::pair<std::string, CoversState>> CoverLoader::take_tried()
{
	if (!any_tried_.load(std::memory_order_acquire))
		return std::nullopt;
	const std::lock_guard lock(mutex_);
	auto one = std::move(tried_.front());
	tried_.erase(tried_.begin());
	any_tried_.store(!tried_.empty(), std::memory_order_relaxed);
	return one;
}

void CoverLoader::go_online()
{
	{
		const std::lock_guard lock(mutex_);
		if (online_from_ != std::chrono::steady_clock::time_point::max())
			return;
		online_from_ = std::chrono::steady_clock::now();
	}
	wake_.notify_one();
}

void CoverLoader::want(const Game &game, Art art)
{
	{
		const std::lock_guard lock(mutex_);
		wanted_.push_back({ game, art, 0 });
	}
	wake_.notify_one();
}

std::optional<Cover> CoverLoader::take()
{
	if (!any_ready_.load(std::memory_order_acquire))
		return std::nullopt;
	const std::lock_guard lock(mutex_);
	Cover cover = std::move(ready_.back());
	ready_.pop_back();
	any_ready_.store(!ready_.empty(), std::memory_order_relaxed);
	return cover;
}

constexpr int OK = 200, NOT_FOUND = 404;
constexpr int TRIES = 3;
constexpr std::chrono::seconds RETRY(5);

// A repository's may be a link: a text with the name of another image beside it.
HttpAnswer CoverLoader::fetch_image(const std::string &url) const
{
	constexpr size_t LINK_BYTES_MAX = 255;
	HttpAnswer answer = fetch_({ url, FILE_BYTES_MAX, &stop_ });
	const std::string &name = answer.body;
	if (answer.status != OK || name.size() > LINK_BYTES_MAX || !is_image(name) || name.find_first_of("/\n") != std::string::npos)
		return answer;
	return fetch_({ url_of(folder_of(url), name), FILE_BYTES_MAX, &stop_ });
}

CoversState CoverLoader::try_address(const std::string &address, const std::vector<Game> &games) const
{
	if (!fetch_)
		return CoversState::Silent;
	std::vector<Game> with = games;
	if (address.contains('{')) {
		// What an address for everyone has, for when the user's games aren't there.
		with.push_back({ .title_id = 0x4D5307E6, .name = "", .path = "" });
		with.push_back({ .title_id = 0x545408A7, .name = "", .path = "" });
		with.push_back({ .kind = GameKind::Rom, .name = "", .path = "/Tetris (World) (Rev 1).gb", .system = "Game Boy" });
		with.push_back({ .kind = GameKind::Rom, .name = "", .path = "/Super Mario Bros. (World).nes", .system = "NES" });
	} else if (const int status = fetch_({ address, FILE_BYTES_MAX, &stop_ }).status; status == 0 || status == OK) {
		return status ? CoversState::Works : CoversState::Silent;
	}
	for (const Game &game : with) {
		for (const std::string &url : cover_urls(address, game, Art::Cover)) {
			const HttpAnswer answer = fetch_image(url);
			if (answer.status == 0)
				return CoversState::Silent;
			if (answer.status == OK && make(Art::Cover, answer.body))
				return CoversState::Works;
		}
	}
	return CoversState::Empty;
}

// In each address until one has it.
CoverLoader::Found CoverLoader::look_online(const std::vector<std::string> &addresses, const Game &game, Art art, std::string &image) const
{
	Found found = Found::Nowhere;
	for (const std::string &address : addresses) {
		for (const std::string &url : cover_urls(address, game, art)) {
			HttpAnswer answer = fetch_image(url);
			if (answer.status == NOT_FOUND)
				continue;
			if (answer.status == OK && make(art, answer.body)) {
				image = std::move(answer.body);
				return Found::Image;
			}
			if (found != Found::NoAnswer)
				found = answer.status == 0 ? Found::NoAnswer : Found::Unclear;
			break;
		}
	}
	return found;
}

// The marks of what the last addresses didn't have.
void CoverLoader::forget_missing() const
{
	for (const FileEntry &entry : list_entries(folder_)) {
		if (!entry.folder && !entry.bytes && (entry.name.ends_with(".web") || entry.name.ends_with(".wide")))
			(void)remove(join_path(folder_, entry.name).c_str());
	}
}

std::optional<CoverLoader::Made> CoverLoader::from_disk(const Game &game, Art art, bool icon, uint64_t shown) const
{
	Made made{ {}, ready_name(folder_, game, art), 0 };
	for (const std::string &place : places_of(folder_, game, art)) {
		const uint64_t mark = image_mark(place);
		if (!mark)
			continue;
		// Only the first one's is kept, so that it's known by its mark alone.
		if (!made.mark)
			made.mark = mark;
		if (made.mark == shown)
			return std::nullopt;
		if (stop_)
			return Made();
		if (const auto image = make(art, load_image(place))) {
			made.levels = stop_ ? Levels() : compress(*image, size_of(art).levels);
			made.ready = mark == made.mark ? made.ready : "";
			return made;
		}
	}
	if (!icon || made.mark)
		return Made();
	made.mark = image_mark(game.path);
	if (made.mark && made.mark == shown)
		return std::nullopt;
	if (const auto image = package_icon(game))
		made.levels = compress(*image, size_of(art).levels);
	return made;
}

void CoverLoader::keep(const Made &made, Art art)
{
	if (made.ready.empty() || made.levels.empty())
		return;
	const std::lock_guard lock(keeping_);
	(void)mkdir(folder_.c_str(), 0777);
	(void)mkdir(ready_folder(folder_).c_str(), 0777);
	(void)save_ready(made.ready, art, made.mark, made.levels);
}

std::optional<CoverLoader::Made> CoverLoader::prepare(const Wanted &wanted, const std::vector<std::string> &addresses, bool online, uint64_t shown)
{
	const auto &[game, art, tries] = wanted;
	const std::string kept = kept_name(folder_, game, art);
	if (!online) {
		const bool may_look = fetch_ && !is_there(kept)
			&& std::any_of(addresses.begin(), addresses.end(), [&](const std::string &address) { return !cover_urls(address, game, art).empty(); });
		auto made = from_disk(game, art, art == Art::Cover && !may_look, shown);
		if (made && made->levels.empty() && may_look)
			wanted_online_.push_back(wanted);
		return made;
	}
	std::string image;
	const Found found = look_online(addresses, game, art, image);
	if (stop_)
		return Made();
	if (found == Found::Image || found == Found::Nowhere) {
		(void)mkdir(folder_.c_str(), 0777);
		(void)save_file(kept, image);
	} else if (found == Found::NoAnswer && tries + 1 < TRIES) {
		wanted_online_.insert(wanted_online_.begin(), { game, art, tries + 1 });
		const std::lock_guard lock(mutex_);
		online_from_ = std::chrono::steady_clock::now() + RETRY;
	}
	return from_disk(game, art, art == Art::Cover, 0);
}

void CoverLoader::hand_over(const Wanted &wanted, Levels levels, std::chrono::steady_clock::time_point began)
{
	const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began);
	const std::lock_guard lock(mutex_);
	ready_.push_back({ wanted.game.path, wanted.art, std::move(levels), static_cast<int>(took.count()) });
	any_ready_.store(true, std::memory_order_release);
}

void CoverLoader::run(void (*on_start)())
{
	if (on_start)
		on_start();
	std::unique_lock lock(mutex_);
	while (true) {
		const auto may_go = [this] { return !wanted_online_.empty() && std::chrono::steady_clock::now() >= online_from_; };
		while (!stop_ && !forget_ && wanted_.empty() && to_check_.empty() && to_try_.empty() && !may_go()) {
			if (wanted_online_.empty() || online_from_ == std::chrono::steady_clock::time_point::max())
				wake_.wait(lock);
			else
				wake_.wait_until(lock, online_from_);
		}
		if (stop_)
			return;
		if (std::exchange(forget_, false)) {
			lock.unlock();
			forget_missing();
			lock.lock();
			continue;
		}
		const std::vector<std::string> addresses = addresses_;
		if (wanted_.empty() && !to_check_.empty()) {
			const auto [shown_one, mark] = std::move(to_check_.back());
			to_check_.pop_back();
			lock.unlock();
			finish(shown_one, addresses, false, mark, std::chrono::steady_clock::now());
			lock.lock();
			continue;
		}
		if (wanted_.empty() && !to_try_.empty()) {
			const std::string address = to_try_.front();
			to_try_.erase(to_try_.begin());
			const std::vector<Game> games = try_with_;
			lock.unlock();
			const CoversState state = try_address(address, games);
			lock.lock();
			if (!stop_) {
				tried_.emplace_back(address, state);
				any_tried_.store(true, std::memory_order_release);
			}
			continue;
		}
		// Only this thread touches the ones for the network.
		const bool online = wanted_.empty();
		std::vector<Wanted> &from = online ? wanted_online_ : wanted_;
		const Wanted wanted = std::move(from.back());
		from.pop_back();
		lock.unlock();
		const auto began = std::chrono::steady_clock::now();
		const std::string ready = ready_name(folder_, wanted.game, wanted.art);
		uint64_t shown = 0;
		if (!online) {
			if (Levels levels = load_ready(ready, wanted.art, shown); !levels.empty())
				hand_over(wanted, std::move(levels), began);
			else
				shown = 0;
		}
		// Those wanted may be ready too, and come before seeing if this one's still good.
		if (shown) {
			lock.lock();
			to_check_.push_back({ wanted, shown });
			continue;
		}
		finish(wanted, addresses, online, 0, began);
		lock.lock();
	}
}

void CoverLoader::finish(const Wanted &wanted, const std::vector<std::string> &addresses, bool online, uint64_t shown, std::chrono::steady_clock::time_point began)
{
	const auto made = prepare(wanted, addresses, online, shown);
	if (!made || stop_)
		return;
	if (shown && made->levels.empty())
		(void)remove(ready_name(folder_, wanted.game, wanted.art).c_str());
	hand_over(wanted, made->levels, began);
	keep(*made, wanted.art);
}

} // namespace x360
