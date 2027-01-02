// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/downloads.h"

#include <algorithm>
#include <cJSON.h>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <map>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <utility>

#include "core/file.h"
#include "core/kept_file.h"
#include "core/files.h"
#include "services/updater.h"

namespace x360 {
namespace {

using Clock = std::chrono::steady_clock;

constexpr size_t LIST_MAX = 4 * 1024 * 1024, QUEUE_BYTES_MAX = 1024 * 1024, QUEUE_MAX = 100;
constexpr uint64_t SPARE_BYTES = 256 * 1024 * 1024; // what's always left free
constexpr int LONGEST_WAIT_MS = 60 * 1000, WRONG_BLOCKS_MAX = 5;
constexpr int OK = 200, PARTIAL = 206;
constexpr char QUEUE[] = "queue.json";

int64_t milliseconds() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

std::optional<uint64_t> size_of(const std::string &path)
{
	struct stat info;
	return stat(path.c_str(), &info) ? std::nullopt : std::optional(file_bytes(info.st_size));
}

// The sizes of files, each folder read whole the first time.
class Sizes {
public:
	std::optional<uint64_t> of(const std::string &path)
	{
		const size_t slash = path.rfind('/');
		const auto [folder, is_new] = folders_.try_emplace(path.substr(0, slash));
		if (is_new) {
			for (const FileEntry &entry : list_entries(folder->first)) {
				if (!entry.folder)
					folder->second[small(entry.name)] = entry.bytes;
			}
		}
		const auto file = folder->second.find(small(path.substr(slash + 1)));
		return file == folder->second.end() ? std::nullopt : std::optional(file->second);
	}

private:
	// The console's disk takes a name in any case as the same.
	static std::string small(std::string name)
	{
		std::transform(name.begin(), name.end(), name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
		return name;
	}

	std::map<std::string, std::unordered_map<std::string, uint64_t>> folders_;
};

struct OpenFile {
	explicit OpenFile(int opened) : file(opened) {}
	~OpenFile()
	{
		if (file >= 0)
			(void)close(file);
	}
	OpenFile(const OpenFile &) = delete;
	OpenFile &operator=(const OpenFile &) = delete;

	bool put(std::string_view bytes) const
	{
		while (!bytes.empty()) {
			const ssize_t count = write(file, bytes.data(), bytes.size());
			if (count <= 0)
				return false;
			bytes.remove_prefix(static_cast<size_t>(count));
		}
		return true;
	}

	const int file;
};

void make_folders(const std::string &path)
{
	for (size_t at = path.find('/', path.find('/') + 1); at != std::string::npos; at = path.find('/', at + 1))
		(void)mkdir(path.substr(0, at).c_str(), 0777);
}

void remove_all(const std::string &folder)
{
	struct stat info;
	if (stat(folder.c_str(), &info))
		return;
	for (const FileEntry &entry : list_entries(folder)) {
		const std::string path = join_path(folder, entry.name);
		entry.folder ? remove_all(path) : static_cast<void>(::remove(path.c_str()));
	}
	(void)rmdir(folder.c_str());
}

// A stable name for the folder a game is gathered in.
std::string short_name(const Download &download) { return sha256(download.server + "\n" + download.game.id).substr(0, 16); }

} // namespace

Downloads::Downloads(DownloadSettings settings) : settings_(std::move(settings)), thread_([this] { run(); }) {}

Downloads::~Downloads()
{
	{
		const std::lock_guard lock(mutex_);
		ending_ = true;
		stop_ = true;
	}
	wake_.notify_one();
	thread_.join();
}

// From the screen's thread

Downloads::Item *Downloads::find(const std::string &id)
{
	const auto found = std::find_if(items_.begin(), items_.end(), [&](const Item &item) { return item.shown.game.id == id && !item.removed; });
	return found == items_.end() ? nullptr : &*found;
}

void Downloads::change(const std::string &id, const std::function<void(Item &)> &how)
{
	{
		const std::lock_guard lock(mutex_);
		Item *const item = find(id);
		if (!item)
			return;
		how(*item);
		unsaved_ = true;
		if (current_ == id)
			stop_ = true;
	}
	wake_.notify_one();
}

void Downloads::add(const std::string &server, const ServerGame &game)
{
	{
		const std::lock_guard lock(mutex_);
		std::erase_if(items_, [&](const Item &item) { return item.shown.game.id == game.id && item.shown.state == Download::Done; });
		if (find(game.id) || items_.size() == QUEUE_MAX)
			return;
		items_.push_back({ { server, game, Download::Waiting, Download::None, 0, game.bytes, 0, 0 } });
		unsaved_ = true;
	}
	wake_.notify_one();
}

void Downloads::hold(bool held)
{
	{
		const std::lock_guard lock(mutex_);
		if (held_ == held)
			return;
		held_ = held;
		if (Item *const item = held ? find(current_) : nullptr; item && item->shown.state == Download::Running) {
			item->shown.state = Download::Waiting;
			item->shown.speed = 0;
			stop_ = true;
		}
	}
	wake_.notify_all();
}

void Downloads::pause(const std::string &id)
{
	change(id, [](Item &item) {
		if (item.shown.state != Download::Done)
			item.shown.state = Download::Paused;
	});
}

void Downloads::resume(const std::string &id)
{
	change(id, [](Item &item) {
		if (item.shown.state == Download::Paused || item.shown.state == Download::Failed || item.shown.state == Download::Retrying)
			item.shown.state = Download::Waiting;
	});
}

void Downloads::remove(const std::string &id)
{
	change(id, [](Item &item) { item.removed = true; });
}

std::vector<Download> Downloads::list() const
{
	const std::lock_guard lock(mutex_);
	std::vector<Download> list;
	for (const Item &item : items_) {
		if (!item.removed)
			list.push_back(item.shown);
	}
	return list;
}

// On its own thread

std::string Downloads::folder_of(const Download &download) const { return settings_.folder + "/" + short_name(download); }

void Downloads::load()
{
	const std::string text = load_kept(settings_.folder + "/" + QUEUE, QUEUE_BYTES_MAX).text;
	const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete);
	const auto text_of = [](const cJSON *object, const char *name) -> std::string {
		const cJSON *const value = cJSON_GetObjectItemCaseSensitive(object, name);
		return cJSON_IsString(value) ? value->valuestring : "";
	};
	const std::lock_guard lock(mutex_);
	const cJSON *one;
	cJSON_ArrayForEach(one, cJSON_GetObjectItemCaseSensitive(json.get(), "downloads")) {
		Item item;
		Download &download = item.shown;
		download.server = text_of(one, "server");
		download.game = { text_of(one, "id"), text_of(one, "name"), text_of(one, "system"), 0, text_of(one, "files") };
		const cJSON *const bytes = cJSON_GetObjectItemCaseSensitive(one, "size");
		download.game.bytes = download.total = cJSON_IsNumber(bytes) && bytes->valuedouble >= 0 ? static_cast<uint64_t>(bytes->valuedouble) : 0;
		// Only to show it until it goes on, which counts what's on the disk.
		const cJSON *const done = cJSON_GetObjectItemCaseSensitive(one, "done");
		download.done = cJSON_IsNumber(done) && done->valuedouble >= 0 ? std::min(static_cast<uint64_t>(done->valuedouble), download.total) : 0;
		download.state = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(one, "paused")) ? Download::Paused : Download::Waiting;
		if (!download.server.empty() && is_file_name(download.game.id) && !find(download.game.id) && items_.size() < QUEUE_MAX)
			items_.push_back(std::move(item));
	}
}

void Downloads::save()
{
	const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(cJSON_CreateObject(), cJSON_Delete);
	cJSON *const list = cJSON_AddArrayToObject(json.get(), "downloads");
	for (const Download &download : this->list()) {
		if (download.state == Download::Done)
			continue;
		cJSON *const one = cJSON_CreateObject();
		cJSON_AddStringToObject(one, "server", download.server.c_str());
		cJSON_AddStringToObject(one, "id", download.game.id.c_str());
		cJSON_AddStringToObject(one, "name", download.game.name.c_str());
		cJSON_AddStringToObject(one, "system", download.game.system.c_str());
		cJSON_AddStringToObject(one, "files", download.game.files.c_str());
		cJSON_AddNumberToObject(one, "size", static_cast<double>(download.game.bytes));
		cJSON_AddNumberToObject(one, "done", static_cast<double>(download.done));
		cJSON_AddBoolToObject(one, "paused", download.state == Download::Paused);
		cJSON_AddItemToArray(list, one);
	}
	const std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_PrintUnformatted(json.get()), cJSON_free);
	if (text)
		(void)save_kept(settings_.folder + "/" + QUEUE, text.get(), QUEUE_BYTES_MAX);
}

void Downloads::run()
{
	if (settings_.on_thread)
		settings_.on_thread();
	make_folders(settings_.folder + "/");
	load();
	int wait_ms = settings_.first_wait_ms;
	std::unique_lock lock(mutex_);
	while (!ending_) {
		if (const auto gone = std::find_if(items_.begin(), items_.end(), [](const Item &item) { return item.removed; }); gone != items_.end()) {
			const Item item = *gone;
			items_.erase(gone);
			lock.unlock();
			if (item.shown.state != Download::Done)
				remove_all(folder_of(item.shown));
			lock.lock();
			continue;
		}
		if (std::exchange(unsaved_, false)) {
			lock.unlock();
			save();
			lock.lock();
			continue;
		}
		const auto next = std::find_if(items_.begin(), items_.end(), [](const Item &item) { return item.shown.state == Download::Waiting; });
		if (next == items_.end() || held_) {
			wake_.wait(lock);
			continue;
		}
		next->shown.state = Download::Running;
		next->shown.speed = 0;
		const Download download = next->shown;
		const std::string id = current_ = download.game.id;
		stop_ = false;
		progress_ = 0;
		speed_since_ = milliseconds();
		speed_bytes_ = 0;
		lock.unlock();
		const Download::Error error = bring(download);
		lock.lock();
		current_.clear();
		Item *const item = find(id);
		if (!item || item->shown.state != Download::Running) // paused or removed meanwhile
			continue;
		item->shown.speed = 0;
		item->shown.error = error;
		if (error == Download::None) {
			item->shown.state = Download::Done;
			item->shown.done = item->shown.total;
			unsaved_ = true;
			arrived_++;
			wait_ms = settings_.first_wait_ms;
		} else if (error == Download::Network) {
			// It goes on by itself when the network is back, sooner if it was doing well.
			if (progress_ >= SERVER_BLOCK)
				wait_ms = settings_.first_wait_ms;
			item->shown.state = Download::Retrying;
			const auto until = Clock::now() + std::chrono::milliseconds(wait_ms);
			wait_ms = std::min(wait_ms * 2, LONGEST_WAIT_MS);
			while (!ending_ && !unsaved_ && Clock::now() < until) {
				if (Item *const waiting = find(id))
					waiting->shown.retry_in = static_cast<int>(std::chrono::ceil<std::chrono::seconds>(until - Clock::now()).count());
				wake_.wait_for(lock, std::min<Clock::duration>(until - Clock::now(), std::chrono::seconds(1)));
			}
			if (Item *const waiting = find(id); waiting && waiting->shown.state == Download::Retrying)
				waiting->shown.state = Download::Waiting;
		} else {
			item->shown.state = Download::Failed;
		}
	}
}

void Downloads::count(uint64_t bytes)
{
	const int64_t now = milliseconds();
	const std::lock_guard lock(mutex_);
	progress_ += bytes;
	speed_bytes_ += bytes;
	Item *const item = find(current_);
	if (!item)
		return;
	item->shown.done += bytes;
	if (now - speed_since_ >= 1000) {
		item->shown.speed = static_cast<uint32_t>(speed_bytes_ * 1000 / static_cast<uint64_t>(now - speed_since_));
		speed_since_ = now;
		speed_bytes_ = 0;
	}
}

Download::Error Downloads::bring(const Download &download)
{
	const std::string folder = folder_of(download), kept = folder + "/files.json";
	// The list it began with is the one it ends with, unless it no longer matches what the server has.
	std::string text = load_file(kept, LIST_MAX);
	if (text.empty()) {
		const HttpAnswer answer = settings_.fetch({ url_of(download.server, download.game.files), LIST_MAX, &stop_, nullptr });
		if (answer.status != OK)
			return answer.status >= 400 && answer.status < 500 ? Download::Server : Download::Network;
		text = answer.body;
	}
	const auto files = parse_server_files(text);
	if (!files)
		return Download::Server;
	make_folders(folder + "/");

	// Looked at only once, and a folder at a time: a game may have thousands of files, and the disk takes long with each.
	struct Found {
		bool placed = false;
		std::optional<uint64_t> part;
	};
	std::vector<Found> found;
	Sizes sizes;
	found.reserve(files->size());
	uint64_t total = 0, here = 0;
	for (const ServerFile &file : *files) {
		if (stop_)
			return Download::Network;
		total += file.bytes;
		const auto size = sizes.of(settings_.drive + file.path);
		if (size && *size != file.bytes)
			return Download::Exists;
		found.push_back({ size.has_value(), size ? std::nullopt : sizes.of(folder + "/" + file.path) });
		here += size ? file.bytes : found.back().part.value_or(0);
	}
	if (settings_.free_bytes && settings_.free_bytes(settings_.drive) < total - std::min(here, total) + SPARE_BYTES)
		return Download::NoSpace;
	if (!save_file(kept, text))
		return Download::Storage;
	{
		const std::lock_guard lock(mutex_);
		if (Item *const item = find(download.game.id)) {
			item->shown.total = total;
			item->shown.done = 0;
			item->shown.error = Download::None;
		}
	}
	for (size_t i = 0; i < files->size(); i++) {
		const ServerFile &file = (*files)[i];
		if (stop_)
			return Download::Network;
		if (found[i].placed || found[i].part == file.bytes) {
			const std::lock_guard lock(mutex_);
			if (Item *const item = find(download.game.id))
				item->shown.done += file.bytes;
			continue;
		}
		const Download::Error error = bring_file(download, file, folder + "/" + file.path);
		if (error == Download::Server || error == Download::Damaged)
			(void)::remove(kept.c_str()); // the server may have a new one
		if (error != Download::None)
			return error;
	}
	return place(*files, folder);
}

Download::Error Downloads::bring_file(const Download &download, const ServerFile &file, const std::string &part)
{
	make_folders(part);
	// Only whole blocks count, as each was checked before it was written.
	uint64_t at = size_of(part).value_or(0);
	at = at >= file.bytes ? file.bytes : at - at % SERVER_BLOCK;
	{
		const std::lock_guard lock(mutex_);
		if (Item *const item = find(download.game.id))
			item->shown.done += at;
	}
	const OpenFile out(open(part.c_str(), O_WRONLY | O_CREAT | (at ? 0 : O_TRUNC), 0644));
	if (out.file < 0 || !seek_to(out.file, at))
		return Download::Storage;
	std::string block;
	block.reserve(static_cast<size_t>(std::min(SERVER_BLOCK, file.bytes - at)));
	int wrong = 0;
	while (at < file.bytes) {
		bool damaged = false, full = false, answered = false;
		block.clear();
		const StreamEnd end = settings_.pull({ url_of(download.server, file.path), at,
			[&](std::string_view piece) {
				answered = true;
				while (!piece.empty()) {
					const size_t size = static_cast<size_t>(std::min(SERVER_BLOCK, file.bytes - at));
					const std::string_view taken = piece.substr(0, size - block.size());
					block += taken;
					piece.remove_prefix(taken.size());
					if (block.size() < size)
						return true;
					if (sha256(block) != file.blocks[static_cast<size_t>(at / SERVER_BLOCK)]) {
						damaged = true;
						return false;
					}
					if (!out.put(block)) {
						full = true;
						return false;
					}
					at += size;
					count(size);
					block.clear();
					wrong = 0;
					if (at == file.bytes)
						return piece.empty();
				}
				return true;
			},
			&stop_ });
		if (full)
			return Download::Storage;
		if (stop_)
			return Download::Network;
		// That block alone is asked for again.
		if (damaged && ++wrong < WRONG_BLOCKS_MAX)
			continue;
		if (damaged)
			return Download::Damaged;
		if (at == file.bytes)
			break;
		if (end.status >= 400 && end.status < 500)
			return Download::Server;
		if (end.whole && answered && (end.status == OK || end.status == PARTIAL))
			return Download::Server; // it's shorter there than the list says
		return Download::Network;
	}
	return Download::None;
}

Download::Error Downloads::place(const std::vector<ServerFile> &files, const std::string &folder)
{
	std::string made;
	for (const ServerFile &file : files) {
		if (stop_)
			return Download::Network;
		const std::string from = folder + "/" + file.path, to = settings_.drive + file.path;
		if (!size_of(from) && size_of(to)) // it got there before the console was turned off
			continue;
		if (const std::string parent = to.substr(0, to.rfind('/')); parent != made) {
			make_folders(to);
			made = parent;
		}
		if (rename(from.c_str(), to.c_str()))
			return Download::Storage;
	}
	remove_all(folder);
	return Download::None;
}

} // namespace x360
