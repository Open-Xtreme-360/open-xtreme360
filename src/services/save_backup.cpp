// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/save_backup.h"

#include <algorithm>
#include <array>
#include <cJSON.h>
#include <cstdio>
#include <cstdlib>
#include <mbedtls/sha256.h>
#include <sys/stat.h>

#include "core/files.h"
#include "core/game_server.h"

namespace x360 {
namespace {

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

constexpr size_t LIST_BYTES_MAX = 4 * 1024 * 1024, ANSWER_BYTES_MAX = 4096, BLOCK_BYTES = 64 * 1024, FILES_MAX = 500, VERSIONS_MAX = 10;
constexpr uint64_t FILE_BYTES_MAX = 512 * 1024 * 1024; // the server's too
constexpr char SAVES[] = "00000001"; // the kind of content they are
constexpr char CONTENT[] = "Content", OWN[] = "Xtreme360/saves"; // in each drive
constexpr int OK = 200, CREATED = 201, UNAUTHORIZED = 401, CONFLICT = 409, NO_SPACE = 507;

struct CloseFile {
	void operator()(FILE *file) const { fclose(file); }
};
using File = std::unique_ptr<FILE, CloseFile>;

class Sum {
public:
	Sum()
	{
		mbedtls_sha256_init(&context_);
		(void)mbedtls_sha256_starts(&context_, 0);
	}
	~Sum() { mbedtls_sha256_free(&context_); }
	Sum(const Sum &) = delete;
	Sum &operator=(const Sum &) = delete;
	void add(std::string_view data) { (void)mbedtls_sha256_update(&context_, reinterpret_cast<const unsigned char *>(data.data()), data.size()); }
	std::string end()
	{
		unsigned char hash[32] = {};
		(void)mbedtls_sha256_finish(&context_, hash);
		std::string text;
		for (const unsigned char byte : hash) {
			char digits[3];
			snprintf(digits, sizeof digits, "%02x", byte);
			text += digits;
		}
		return text;
	}

private:
	mbedtls_sha256_context context_;
};

std::string hex(uint64_t value, int digits)
{
	char text[17];
	snprintf(text, sizeof text, "%0*llX", digits, static_cast<unsigned long long>(value));
	return text;
}

bool is_hex(std::string_view text, size_t digits, bool capitals)
{
	return text.size() == digits && std::all_of(text.begin(), text.end(), [&](char c) { return (c >= '0' && c <= '9') || (capitals ? c >= 'A' && c <= 'F' : c >= 'a' && c <= 'f'); });
}

std::string text_of(const cJSON *object, const char *name)
{
	const cJSON *const value = cJSON_GetObjectItemCaseSensitive(object, name);
	return cJSON_IsString(value) ? value->valuestring : "";
}

// Of the file as it's on the disk. Empty if it can't be read.
std::string sum_of(const std::string &path, const std::atomic<bool> &stop)
{
	const File file(fopen(path.c_str(), "rb"));
	std::vector<char> block(BLOCK_BYTES);
	Sum sum;
	while (file && !stop) {
		const size_t got = fread(block.data(), 1, block.size(), file.get());
		sum.add({ block.data(), got });
		if (got < block.size())
			return ferror(file.get()) ? "" : sum.end();
	}
	return "";
}

std::string folder_of(const SaveOwner &owner, const SavePlace &place) { return "saves/" + place.mark + "/" + hex(owner.profile, 16); }

SaveBackupStatus::Problem problem_of(int status)
{
	return status == UNAUTHORIZED ? SaveBackupStatus::Refused : status == NO_SPACE ? SaveBackupStatus::NoSpace : status == CONFLICT ? SaveBackupStatus::Damaged : SaveBackupStatus::Network;
}

} // namespace

uint64_t SaveVersion::bytes() const
{
	uint64_t all = 0;
	for (const SaveFile &file : files)
		all += file.bytes;
	return all;
}

int64_t time_of_version(std::string_view when)
{
	constexpr size_t DAY = 8, WHOLE = 15;
	const auto digits = [&](size_t from, size_t count) {
		int64_t value = 0;
		for (const char c : when.substr(from, count))
			value = c >= '0' && c <= '9' && value >= 0 ? value * 10 + (c - '0') : -1;
		return value;
	};
	if (when.size() != WHOLE || when[DAY] != '-')
		return 0;
	const int64_t year = digits(0, 4), month = digits(4, 2), day = digits(6, 2), hour = digits(9, 2), minute = digits(11, 2), second = digits(13, 2);
	if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60)
		return 0;
	// Days since 1970, with the years counted from March.
	const int64_t shifted = month > 2 ? year : year - 1, of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
	const int64_t days = shifted * 365 + shifted / 4 - shifted / 100 + shifted / 400 + of_year - 719468;
	return ((days * 24 + hour) * 60 + minute) * 60 + second;
}

std::optional<SavedGames> parse_saves(std::string_view text)
{
	const Json json(cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete);
	const cJSON *const titles = cJSON_GetObjectItemCaseSensitive(json.get(), "titles");
	if (!cJSON_IsArray(titles))
		return std::nullopt;
	SavedGames games;
	const cJSON *item, *version, *file;
	cJSON_ArrayForEach(item, titles) {
		const std::string title = text_of(item, "title");
		if (!is_hex(title, 8, true))
			continue;
		std::vector<SaveVersion> versions;
		cJSON_ArrayForEach(version, cJSON_GetObjectItemCaseSensitive(item, "versions")) {
			SaveVersion one = { text_of(version, "when"), text_of(version, "mark"), {} };
			bool good = time_of_version(one.when) && versions.size() < VERSIONS_MAX;
			cJSON_ArrayForEach(file, cJSON_GetObjectItemCaseSensitive(version, "files")) {
				const cJSON *const bytes = cJSON_GetObjectItemCaseSensitive(file, "bytes");
				SaveFile saved = { text_of(file, "name"), 0, text_of(file, "sha256") };
				// Its name becomes a path on the console.
				good = good && is_file_name(saved.name) && is_hex(saved.sha256, 64, false) && cJSON_IsNumber(bytes) && bytes->valuedouble >= 0
					&& bytes->valuedouble <= static_cast<double>(FILE_BYTES_MAX) && one.files.size() < FILES_MAX;
				if (!good)
					break;
				saved.bytes = static_cast<uint64_t>(bytes->valuedouble);
				one.files.push_back(std::move(saved));
			}
			if (good && !one.files.empty())
				versions.push_back(std::move(one));
		}
		std::sort(versions.begin(), versions.end(), [](const SaveVersion &a, const SaveVersion &b) { return a.when > b.when; });
		if (!versions.empty())
			games[static_cast<uint32_t>(strtoul(title.c_str(), nullptr, 16))] = std::move(versions);
	}
	return games;
}

SaveBackup::SaveBackup(Settings settings) : settings_(std::move(settings)), thread_([this] { run(); }) {}

SaveBackup::~SaveBackup()
{
	{
		const std::lock_guard lock(mutex_);
		stop_ = true;
	}
	wake_.notify_all();
	thread_.join();
}

void SaveBackup::back_up(const SaveOwner &owner)
{
	{
		const std::lock_guard lock(mutex_);
		if (std::any_of(wanted_.begin(), wanted_.end(), [&](const Wanted &one) { return one.when.empty() && one.owner == owner; }))
			return;
		wanted_.push_back({ owner });
	}
	wake_.notify_all();
}

void SaveBackup::restore(const SaveOwner &owner, uint32_t title, const std::string &when, const std::string &place)
{
	{
		const std::lock_guard lock(mutex_);
		wanted_.push_back({ owner, title, when, place });
	}
	wake_.notify_all();
}

bool SaveBackup::busy() const
{
	const std::lock_guard lock(mutex_);
	return working_ || !wanted_.empty();
}

SaveBackupStatus SaveBackup::status() const
{
	const std::lock_guard lock(mutex_);
	return status_;
}

void SaveBackup::change(const std::function<void(SaveBackupStatus &)> &how)
{
	{
		const std::lock_guard lock(mutex_);
		how(status_);
	}
	changes_.fetch_add(1, std::memory_order_release);
}

void SaveBackup::run()
{
	if (settings_.on_thread)
		settings_.on_thread();
	for (;;) {
		Wanted wanted;
		{
			std::unique_lock lock(mutex_);
			working_ = false;
			wake_.wait(lock, [&] { return stop_ || !wanted_.empty(); });
			if (stop_)
				return;
			wanted = wanted_.front();
			wanted_.erase(wanted_.begin());
			working_ = true;
		}
		const bool restoring = !wanted.when.empty();
		change([&](SaveBackupStatus &status) {
			status.state = restoring ? SaveBackupStatus::Restoring : SaveBackupStatus::Copying;
			status.restoring = restoring;
			status.problem = SaveBackupStatus::None;
			status.sent = 0;
		});
		const Problem problem = restoring ? bring(wanted) : send_all(wanted.owner);
		if (stop_)
			return;
		change([&](SaveBackupStatus &status) {
			status.state = problem ? SaveBackupStatus::Failed : restoring ? SaveBackupStatus::Restored : SaveBackupStatus::Copied;
			status.problem = problem;
		});
	}
}

SaveBackup::Problem SaveBackup::list(const SaveOwner &owner)
{
	SavedGames all;
	for (const SavePlace &place : owner.places) {
		const HttpAnswer answer = settings_.fetch({ url_of(owner.server, folder_of(owner, place)), LIST_BYTES_MAX, &stop_ });
		auto games = answer.status == OK ? parse_saves(answer.body) : std::nullopt;
		if (!games)
			return problem_of(answer.status);
		for (auto &[title, versions] : *games) {
			for (SaveVersion &one : versions) {
				one.place = place.mark;
				one.root = place.root;
				all[title].push_back(std::move(one));
			}
		}
	}
	for (auto &[title, versions] : all)
		std::stable_sort(versions.begin(), versions.end(), [](const SaveVersion &a, const SaveVersion &b) { return a.when > b.when; });
	change([&](SaveBackupStatus &status) { status.games = std::make_shared<SavedGames>(std::move(all)); });
	return SaveBackupStatus::None;
}

SaveBackup::Problem SaveBackup::send_all(const SaveOwner &owner)
{
	if (const Problem problem = list(owner))
		return problem;
	Problem first = SaveBackupStatus::None;
	uint32_t sent = 0;
	for (const SavePlace &place : owner.places) {
		const Problem problem = send_place(owner, place, sent);
		first = first ? first : problem;
		if (stop_ || problem == SaveBackupStatus::Network || problem == SaveBackupStatus::Refused || problem == SaveBackupStatus::NoSpace)
			break;
	}
	if (!sent || stop_)
		return first;
	change([&](SaveBackupStatus &status) { status.sent = sent; });
	const Problem problem = list(owner);
	return first ? first : problem;
}

SaveBackup::Problem SaveBackup::send_place(const SaveOwner &owner, const SavePlace &place, uint32_t &sent)
{
	const std::shared_ptr<const SavedGames> kept = status().games;
	const std::string home = join_path(join_path(place.root, CONTENT), hex(owner.profile, 16));
	Problem first = SaveBackupStatus::None;
	for (const FileEntry &title : list_entries(home)) {
		if (stop_)
			return first;
		if (!title.folder || !is_hex(title.name, 8, true))
			continue;
		const std::string folder = join_path(join_path(home, title.name), SAVES);
		std::vector<SaveFile> files;
		Sum mark;
		bool whole = true;
		for (const FileEntry &entry : list_entries(folder)) {
			struct stat info = {};
			whole = whole && !entry.folder && is_file_name(entry.name) && entry.bytes <= FILE_BYTES_MAX && files.size() < FILES_MAX && stat(join_path(folder, entry.name).c_str(), &info) == 0;
			files.push_back({ entry.name, entry.bytes, "" });
			mark.add(entry.name + "/" + std::to_string(entry.bytes) + "/" + std::to_string(static_cast<long long>(info.st_mtime)) + "\n");
		}
		if (files.empty() || !whole)
			continue;
		const auto known = kept->find(static_cast<uint32_t>(strtoul(title.name.c_str(), nullptr, 16)));
		const std::string now = mark.end();
		if (known != kept->end()) {
			const auto last = std::find_if(known->second.begin(), known->second.end(), [&](const SaveVersion &one) { return one.place == place.mark; });
			if (last != known->second.end() && last->mark == now)
				continue;
		}
		// One that fails doesn't keep the others from going, unless there's no one to send them to.
		if (const Problem problem = send(owner, place, title.name, files, now)) {
			first = first ? first : problem;
			if (problem == SaveBackupStatus::Network || problem == SaveBackupStatus::Refused || problem == SaveBackupStatus::NoSpace)
				return first;
			continue;
		}
		sent++;
	}
	return first;
}

SaveBackup::Problem SaveBackup::send(const SaveOwner &owner, const SavePlace &place, const std::string &title, const std::vector<SaveFile> &files, const std::string &mark)
{
	const std::string there = folder_of(owner, place) + "/" + title, here = join_path(join_path(join_path(join_path(place.root, CONTENT), hex(owner.profile, 16)), title), SAVES);
	const Json told(cJSON_CreateObject(), cJSON_Delete);
	cJSON_AddStringToObject(told.get(), "mark", mark.c_str());
	cJSON *const list = cJSON_AddArrayToObject(told.get(), "files");
	for (const SaveFile &one : files) {
		const File file(fopen(join_path(here, one.name).c_str(), "rb"));
		if (!file)
			return SaveBackupStatus::Disk;
		Sum sum;
		uint64_t left = one.bytes;
		bool unreadable = false;
		const auto give = [&](char *to, size_t most) -> size_t {
			const size_t got = fread(to, 1, static_cast<size_t>(std::min<uint64_t>(most, left)), file.get());
			unreadable = unreadable || (left && !got);
			left -= got;
			sum.add({ to, got });
			return got;
		};
		const HttpAnswer answer = settings_.push({ url_of(owner.server, there + "/new/" + one.name), false, one.bytes, give, &stop_ });
		if (unreadable)
			return SaveBackupStatus::Disk;
		if (answer.status != CREATED)
			return problem_of(answer.status);
		const std::string sha256 = sum.end();
		const Json known(cJSON_ParseWithLength(answer.body.data(), answer.body.size()), cJSON_Delete);
		if (left || text_of(known.get(), "sha256") != sha256)
			return SaveBackupStatus::Damaged;
		cJSON *const item = cJSON_CreateObject();
		cJSON_AddStringToObject(item, "name", one.name.c_str());
		cJSON_AddNumberToObject(item, "bytes", static_cast<double>(one.bytes));
		cJSON_AddStringToObject(item, "sha256", sha256.c_str());
		cJSON_AddItemToArray(list, item);
	}
	const std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_PrintUnformatted(told.get()), cJSON_free);
	const std::string_view body = text ? text.get() : "";
	size_t at = 0;
	const auto give = [&](char *to, size_t most) {
		const size_t count = body.copy(to, most, at);
		at += count;
		return count;
	};
	const int status = settings_.push({ url_of(owner.server, there), true, body.size(), give, &stop_ }).status;
	return status == OK || status == CREATED ? SaveBackupStatus::None : problem_of(status);
}

SaveBackup::Problem SaveBackup::bring(const Wanted &wanted)
{
	const auto place = std::find_if(wanted.owner.places.begin(), wanted.owner.places.end(), [&](const SavePlace &one) { return one.mark == wanted.place; });
	if (place == wanted.owner.places.end())
		return SaveBackupStatus::Disk; // it was taken out meanwhile
	// As it is there now, and not as it was when it was chosen.
	if (const Problem problem = list(wanted.owner))
		return problem;
	const std::shared_ptr<const SavedGames> games = status().games;
	const auto game = games->find(wanted.title);
	if (game == games->end())
		return SaveBackupStatus::Network;
	const auto version = std::find_if(game->second.begin(), game->second.end(), [&](const SaveVersion &one) { return one.when == wanted.when && one.place == wanted.place; });
	if (version == game->second.end())
		return SaveBackupStatus::Network;

	const std::string title = hex(wanted.title, 8), profile = hex(wanted.owner.profile, 16), own = join_path(place->root, OWN), coming = join_path(own, "coming");
	(void)delete_tree(coming);
	if (!make_path(coming))
		return SaveBackupStatus::Disk;
	for (const SaveFile &one : version->files) {
		const std::string path = join_path(coming, one.name);
		File file(fopen(path.c_str(), "wb"));
		if (!file)
			return SaveBackupStatus::Disk;
		uint64_t got = 0;
		bool written = true;
		const auto take = [&](std::string_view data) {
			got += data.size();
			written = got <= one.bytes && fwrite(data.data(), 1, data.size(), file.get()) == data.size();
			return written;
		};
		const StreamEnd end = settings_.pull({ url_of(wanted.owner.server, folder_of(wanted.owner, *place) + "/" + title + "/" + wanted.when + "/" + one.name), 0, take, &stop_ });
		written = fclose(file.release()) == 0 && written;
		if (!written)
			return got > one.bytes ? SaveBackupStatus::Damaged : SaveBackupStatus::Disk;
		if (end.status != OK || !end.whole)
			return problem_of(end.status);
		// From the disk, as that's what the game will read.
		if (got != one.bytes || sum_of(path, stop_) != one.sha256)
			return stop_ ? SaveBackupStatus::Network : SaveBackupStatus::Damaged;
	}
	if (stop_)
		return SaveBackupStatus::Network;

	// Only whole folders change places, and what was there goes back if the other can't come.
	const std::string home = join_path(join_path(join_path(place->root, CONTENT), profile), title), there = join_path(home, SAVES);
	const std::string before = join_path(own, "before-" + profile + "-" + title);
	struct stat info;
	const bool had = stat(there.c_str(), &info) == 0;
	if (had && ((stat(before.c_str(), &info) == 0 && !delete_tree(before)) || rename(there.c_str(), before.c_str()) != 0))
		return SaveBackupStatus::Disk;
	if (!make_path(home) || rename(coming.c_str(), there.c_str()) != 0) {
		if (had)
			(void)rename(before.c_str(), there.c_str());
		return SaveBackupStatus::Disk;
	}
	return SaveBackupStatus::None;
}

} // namespace x360
