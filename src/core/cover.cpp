// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/cover.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sys/stat.h>

#include "core/file.h"
#include "core/files.h"
#include "core/game_server.h"
#include "core/package.h"

namespace x360 {
namespace {

constexpr size_t FILE_BYTES_MAX = 8 << 20;
constexpr size_t IMAGES_MAX = 200;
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

std::optional<Image> find_art(const std::string &covers_folder, const Game &game, Art art)
{
	const std::string own = join_path(covers_folder, cover_name(game)) + (art == Art::Cover ? "" : "-wide");
	for (const char *const extension : EXTENSIONS) {
		if (auto image = make(art, load_image(own + extension)))
			return image;
	}
	if (game.kind == GameKind::Folder) {
		for (const char *const extension : EXTENSIONS) {
			if (auto beside = make(art, load_image(folder_of(game.path) + (art == Art::Cover ? "cover" : "background") + extension)))
				return beside;
		}
	}
	return make(art, load_image(kept_name(covers_folder, game, art)));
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

CoverLoader::CoverLoader(std::string covers_folder, void (*on_start)(), Fetch fetch, std::string address)
	: folder_(std::move(covers_folder)), fetch_(std::move(fetch)), address_(std::move(address)), thread_([this, on_start] { run(on_start); })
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
}

void CoverLoader::look_in(std::string address)
{
	{
		const std::lock_guard lock(mutex_);
		address_ = std::move(address);
		forget_ = true;
	}
	wake_.notify_one();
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

HttpAnswer CoverLoader::fetch_art(const std::string &address, const Game &game, Art art) const
{
	HttpAnswer answer;
	for (const char *const extension : { ".jpg", ".png" }) {
		const std::string name = shared_cover_name(game) + (art == Art::Cover ? "" : "-wide") + extension;
		answer = fetch_({ url_of(address, name), FILE_BYTES_MAX, &stop_ });
		if (answer.status != NOT_FOUND)
			break;
	}
	return answer;
}

// The marks of what the last address didn't have.
void CoverLoader::forget_missing() const
{
	for (const FileEntry &entry : list_entries(folder_)) {
		if (!entry.folder && !entry.bytes && (entry.name.ends_with(".web") || entry.name.ends_with(".wide")))
			(void)remove(join_path(folder_, entry.name).c_str());
	}
}

Cover CoverLoader::prepare(const Wanted &wanted, const std::string &address, bool online)
{
	const auto &[game, art, tries] = wanted;
	std::optional<Image> image;
	if (online && !address.empty()) {
		const HttpAnswer answer = fetch_art(address, game, art);
		if (answer.status == OK)
			image = make(art, answer.body);
		if (image || answer.status == NOT_FOUND) {
			(void)mkdir(folder_.c_str(), 0777);
			(void)save_file(kept_name(folder_, game, art), image ? answer.body : "");
		} else if (answer.status == 0 && tries + 1 < TRIES) {
			wanted_online_.insert(wanted_online_.begin(), { game, art, tries + 1 });
			const std::lock_guard lock(mutex_);
			online_from_ = std::chrono::steady_clock::now() + RETRY;
		}
	} else if (!online) {
		image = find_art(folder_, game, art);
	}
	const bool look_online = !online && !image && fetch_ && !address.empty() && !shared_cover_name(game).empty() && !is_there(kept_name(folder_, game, art));
	if (!image && !look_online && art == Art::Cover)
		image = package_icon(game);
	Cover cover = { game.path, art, {}, 0 };
	if (image)
		cover.levels = compress(*image, size_of(art).levels);
	else if (look_online)
		wanted_online_.push_back(wanted);
	return cover;
}

void CoverLoader::run(void (*on_start)())
{
	if (on_start)
		on_start();
	std::unique_lock lock(mutex_);
	while (true) {
		const auto may_go = [this] { return !wanted_online_.empty() && std::chrono::steady_clock::now() >= online_from_; };
		while (!stop_ && !forget_ && wanted_.empty() && !may_go()) {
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
		const std::string address = address_;
		// Only this thread touches the ones for the network.
		const bool online = wanted_.empty();
		std::vector<Wanted> &from = online ? wanted_online_ : wanted_;
		const Wanted wanted = std::move(from.back());
		from.pop_back();
		lock.unlock();
		const auto began = std::chrono::steady_clock::now();
		Cover cover = prepare(wanted, address, online);
		cover.milliseconds = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count());
		lock.lock();
		ready_.push_back(std::move(cover));
		any_ready_.store(true, std::memory_order_release);
	}
}

} // namespace x360
