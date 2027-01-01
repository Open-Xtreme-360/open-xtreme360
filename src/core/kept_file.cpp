// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/kept_file.h"

#include <algorithm>
#include <cJSON.h>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

#include "core/files.h"

namespace x360 {
namespace {

constexpr char COPY[] = ".copy", BROKEN[] = ".broken", VERSION[] = "version";
constexpr char DESCRIPTION[] = "snapshot.json"; // the last to be written, so one without it isn't whole
constexpr size_t SNAPSHOTS = 3, SNAPSHOT_FILE_MAX = 8 * 1024 * 1024;
constexpr int64_t DAY = 24 * 60 * 60;

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
Json parse(std::string_view text) { return { cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete }; }
const cJSON *member(const cJSON *json, const char *name) { return cJSON_GetObjectItemCaseSensitive(json, name); }

bool is_there(const std::string &path)
{
	struct stat info;
	return stat(path.c_str(), &info) == 0;
}

bool is_whole(const std::string &name, const std::string &text)
{
	return name.ends_with(".json") ? cJSON_IsObject(parse(text).get()) : !text.empty();
}

int version_of(const cJSON *json)
{
	const cJSON *const version = member(json, VERSION);
	return cJSON_IsNumber(version) ? version->valueint : 0;
}

std::string print(const cJSON *json, bool spaced)
{
	const std::unique_ptr<char, decltype(&cJSON_free)> text(spaced ? cJSON_Print(json) : cJSON_PrintUnformatted(json), cJSON_free);
	return text ? std::string(text.get()) + "\n" : std::string();
}

// What's only in the other, added. An older version wrote this one without what it didn't know.
void fill(cJSON *json, const cJSON *from)
{
	const cJSON *item;
	cJSON_ArrayForEach(item, from) {
		cJSON *const here = cJSON_GetObjectItemCaseSensitive(json, item->string);
		if (!here)
			cJSON_AddItemToObject(json, item->string, cJSON_Duplicate(item, true));
		else if (cJSON_IsObject(here) && cJSON_IsObject(item))
			fill(here, item);
	}
}

// Which game an element of a list is: two may have had the same place.
std::string key_of(const cJSON *item)
{
	const cJSON *const path = member(item, "path");
	if (!cJSON_IsString(path))
		return {};
	std::string key = path->valuestring;
	for (const char *const name : { "title_id", "disc" }) {
		const cJSON *const number = member(item, name);
		key += "\n" + std::to_string(cJSON_IsNumber(number) ? static_cast<int64_t>(number->valuedouble) : 0);
	}
	return key;
}

void merge(cJSON *kept, const cJSON *known, const cJSON *now);

using ByKey = std::map<std::string, const cJSON *>;
ByKey by_key(const cJSON *list)
{
	ByKey found;
	const cJSON *item;
	cJSON_ArrayForEach(item, list) {
		if (std::string key = key_of(item); !key.empty())
			found.emplace(std::move(key), item);
	}
	return found;
}

cJSON *merge_list(const cJSON *kept, const cJSON *known, const cJSON *now)
{
	const ByKey kept_ones = by_key(kept), known_ones = by_key(known), now_ones = by_key(now);
	cJSON *const merged = cJSON_CreateArray();
	const cJSON *item;
	cJSON_ArrayForEach(item, now) {
		const auto before = kept_ones.find(key_of(item)), same = known_ones.find(key_of(item));
		const bool both = before != kept_ones.end() && same != known_ones.end();
		cJSON *const one = cJSON_Duplicate(both ? before->second : item, true);
		if (both)
			merge(one, same->second, item);
		cJSON_AddItemToArray(merged, one);
	}
	// Those this version can't read, such as a kind of game that came later.
	for (const auto &[key, one] : kept_ones) {
		if (!known_ones.contains(key) && !now_ones.contains(key))
			cJSON_AddItemToArray(merged, cJSON_Duplicate(one, true));
	}
	return merged;
}

// kept is the file, known what this version understands of it, and now what it's to say. Where the last two are the same the
// file stays as it is: there may be more in it than this version understands.
void merge(cJSON *kept, const cJSON *known, const cJSON *now)
{
	const cJSON *item;
	cJSON_ArrayForEach(item, now) {
		const char *const name = item->string;
		cJSON *const here = cJSON_GetObjectItemCaseSensitive(kept, name);
		const cJSON *const same = member(known, name);
		if (!here)
			cJSON_AddItemToObject(kept, name, cJSON_Duplicate(item, true));
		else if (cJSON_IsObject(here) && cJSON_IsObject(item) && cJSON_IsObject(same))
			merge(here, same, item);
		else if (cJSON_IsArray(here) && cJSON_IsArray(item) && cJSON_IsArray(same) && !by_key(here).empty())
			cJSON_ReplaceItemInObjectCaseSensitive(kept, name, merge_list(here, same, item));
		else if (!same || !cJSON_Compare(same, item, true))
			cJSON_ReplaceItemInObjectCaseSensitive(kept, name, cJSON_Duplicate(item, true));
	}
	cJSON_ArrayForEach(item, known) {
		if (!member(now, item->string))
			cJSON_DeleteItemFromObjectCaseSensitive(kept, item->string);
	}
}

std::string merged(const std::string &kept, const std::string &known, const std::string &now)
{
	if (kept == known)
		return now;
	const Json to = parse(kept), same = parse(known), next = parse(now);
	if (!cJSON_IsObject(to.get()) || !cJSON_IsObject(same.get()) || !cJSON_IsObject(next.get()))
		return now;
	const int version = std::max(version_of(to.get()), version_of(next.get()));
	merge(to.get(), same.get(), next.get());
	cJSON_DeleteItemFromObjectCaseSensitive(to.get(), VERSION);
	cJSON_AddNumberToObject(to.get(), VERSION, version);
	return print(to.get(), now.find("\n\t") != std::string::npos);
}

// Newest first.
std::vector<unsigned> snapshots(const std::string &folder)
{
	std::vector<unsigned> numbers;
	if (!is_there(folder))
		return numbers;
	for (const FileEntry &entry : list_entries(folder)) {
		if (entry.folder && !entry.name.empty() && entry.name.size() < 10 && entry.name.find_first_not_of("0123456789") == std::string::npos)
			numbers.push_back(static_cast<unsigned>(strtoul(entry.name.c_str(), nullptr, 10)));
	}
	std::sort(numbers.rbegin(), numbers.rend());
	return numbers;
}

std::string snapshot_folder(const std::string &folder, unsigned number) { return folder + "/" + std::to_string(number); }

void remove_snapshot(const std::string &folder)
{
	(void)remove((folder + "/" + DESCRIPTION).c_str());
	for (const FileEntry &entry : list_entries(folder))
		(void)remove((folder + "/" + entry.name).c_str());
	(void)rmdir(folder.c_str());
}

} // namespace

KeptFile load_kept(const std::string &path, size_t bytes_max)
{
	const size_t slash = path.find_last_of('/') + 1;
	const std::string name = path.substr(slash);
	std::string text = load_file(path, bytes_max);
	if (name.ends_with(".json")) {
		const Json json = parse(text);
		if (cJSON_IsObject(json.get())) {
			if (version_of(json.get()) >= KEPT_VERSION || !is_there(path + COPY))
				return { std::move(text), false };
			const Json copy = parse(load_file(path + COPY, bytes_max));
			if (cJSON_IsObject(copy.get()))
				fill(json.get(), copy.get());
			return { print(json.get(), true), false };
		}
	} else if (!text.empty()) {
		return { std::move(text), false };
	}
	if (is_there(path + COPY))
		text = load_file(path + COPY, bytes_max);
	if (!is_whole(name, text))
		text = from_snapshots(path.substr(0, slash) + BACKUP_FOLDER, name, bytes_max);
	return { text, !text.empty() };
}

SaveResult save_kept(const std::string &path, std::string_view text, size_t bytes_max, Rewrite rewrite)
{
	std::string now(text);
	if (rewrite) {
		if (const std::string kept = load_kept(path, bytes_max).text; !kept.empty())
			now = merged(kept, rewrite(kept), now);
	}
	SaveResult result{ .saved = true };
	if (const std::string here = load_file(path, bytes_max); here != now) {
		// Perhaps it was changed by hand, with a mistake in it.
		if (!is_whole(path, here) && is_there(path))
			(void)rename(path.c_str(), (path + BROKEN).c_str());
		result = save_file(path, now);
	}
	if (result.saved && (!is_there(path + COPY) || load_file(path + COPY, bytes_max) != now))
		result.damaged |= save_file(path + COPY, now).damaged;
	return result;
}

std::string from_snapshots(const std::string &folder, const std::string &name, size_t bytes_max)
{
	for (const unsigned number : snapshots(folder)) {
		const std::string path = snapshot_folder(folder, number) + "/" + name;
		if (!is_there(path))
			continue;
		if (std::string text = load_file(path, bytes_max); is_whole(name, text))
			return text;
	}
	return {};
}

std::vector<std::string> snapshot_names(const std::string &folder)
{
	std::vector<std::string> names;
	const std::vector<unsigned> numbers = snapshots(folder);
	if (numbers.empty())
		return names;
	for (const FileEntry &entry : list_entries(snapshot_folder(folder, numbers[0]))) {
		if (!entry.folder && entry.name != DESCRIPTION)
			names.push_back(entry.name);
	}
	return names;
}

bool take_snapshot(const std::string &folder, const std::vector<SnapshotFile> &files, const std::string &version, int64_t now)
{
	std::vector<unsigned> numbers = snapshots(folder);
	// Those cut short.
	std::erase_if(numbers, [&](unsigned number) {
		if (is_there(snapshot_folder(folder, number) + "/" + DESCRIPTION))
			return false;
		remove_snapshot(snapshot_folder(folder, number));
		return true;
	});
	const std::string newest = numbers.empty() ? "" : snapshot_folder(folder, numbers[0]);
	if (!newest.empty()) {
		const Json about = parse(load_file(newest + "/" + DESCRIPTION, 4096));
		const cJSON *const by = member(about.get(), VERSION), *const at = member(about.get(), "time");
		const int64_t age = cJSON_IsNumber(at) ? now - static_cast<int64_t>(at->valuedouble) : DAY;
		// A console without the right time may be in the past.
		if (cJSON_IsString(by) && by->valuestring == version && std::abs(age) < DAY)
			return false;
	}
	std::vector<std::pair<std::string, std::string>> texts;
	bool changed = false;
	for (const SnapshotFile &file : files) {
		const std::string name = file.name.empty() ? file.path.substr(file.path.find_last_of('/') + 1) : file.name;
		std::string text = load_kept(file.path, SNAPSHOT_FILE_MAX).text;
		if (!is_whole(name, text))
			continue;
		const std::string before = newest.empty() ? "" : newest + "/" + name;
		changed |= before.empty() || !is_there(before) || load_file(before, SNAPSHOT_FILE_MAX) != text;
		texts.emplace_back(name, std::move(text));
	}
	if (!changed)
		return false;
	const unsigned number = numbers.empty() ? 1 : numbers[0] + 1;
	const std::string made = snapshot_folder(folder, number);
	(void)mkdir(folder.c_str(), 0777);
	const Json about(cJSON_CreateObject(), cJSON_Delete);
	cJSON_AddStringToObject(about.get(), VERSION, version.c_str());
	cJSON_AddNumberToObject(about.get(), "time", static_cast<double>(now));
	bool whole = mkdir(made.c_str(), 0777) == 0;
	for (size_t i = 0; whole && i < texts.size(); i++)
		whole = save_file(made + "/" + texts[i].first, texts[i].second).saved;
	if (!whole || !save_file(made + "/" + DESCRIPTION, print(about.get(), true))) {
		remove_snapshot(made);
		return false;
	}
	for (size_t i = SNAPSHOTS - 1; i < numbers.size(); i++)
		remove_snapshot(snapshot_folder(folder, numbers[i]));
	return true;
}

} // namespace x360
