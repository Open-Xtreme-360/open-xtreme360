// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/saved_library.h"

#include <algorithm>
#include <cJSON.h>
#include <cmath>
#include <cstdio>
#include <memory>
#include <unistd.h>
#include <unordered_map>
#include <utility>

namespace x360 {
namespace {

constexpr size_t LIBRARY_BYTES_MAX = 8 * 1024 * 1024;
constexpr double INTEGER_MAX = 9007199254740992.0; // the largest a JSON number keeps exact, 2^53

struct DeleteJson {
	void operator()(cJSON *json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, DeleteJson>;

constexpr struct {
	GameKind kind;
	const char *name;
} KINDS[] = { { GameKind::Folder, "folder" }, { GameKind::GameOnDemand, "god" }, { GameKind::Arcade, "arcade" } };

double read_number(const cJSON *json, const char *key, double max)
{
	const cJSON *const item = cJSON_GetObjectItemCaseSensitive(json, key);
	if (!cJSON_IsNumber(item) || !std::isfinite(item->valuedouble) || item->valuedouble < 0 || item->valuedouble > max)
		return 0;
	return std::floor(item->valuedouble);
}

std::string read_string(const cJSON *json, const char *key)
{
	const cJSON *const item = cJSON_GetObjectItemCaseSensitive(json, key);
	return cJSON_IsString(item) ? item->valuestring : "";
}

bool read_game(const cJSON *json, Game &game)
{
	const std::string kind = read_string(json, "kind");
	const auto found = std::find_if(std::begin(KINDS), std::end(KINDS), [&](const auto &k) { return kind == k.name; });
	game.name = read_string(json, "name");
	game.path = read_string(json, "path");
	if (found == std::end(KINDS) || game.name.empty() || game.path.empty())
		return false;
	game.kind = found->kind;
	game.title_id = static_cast<uint32_t>(read_number(json, "title_id", UINT32_MAX));
	game.disc = static_cast<uint8_t>(read_number(json, "disc", UINT8_MAX));
	game.disc_count = static_cast<uint8_t>(read_number(json, "disc_count", UINT8_MAX));
	game.size_bytes = static_cast<uint64_t>(read_number(json, "size", INTEGER_MAX));
	game.last_played = static_cast<int64_t>(read_number(json, "last_played", INTEGER_MAX));
	game.play_minutes = static_cast<uint32_t>(read_number(json, "play_minutes", UINT32_MAX));
	game.favorite = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "favorite"));
	return true;
}

void add_games(cJSON *array, const std::vector<Game> &games, bool away)
{
	for (const Game &game : games) {
		cJSON *const json = cJSON_CreateObject();
		const auto kind = std::find_if(std::begin(KINDS), std::end(KINDS), [&](const auto &k) { return k.kind == game.kind; });
		cJSON_AddStringToObject(json, "kind", kind->name);
		cJSON_AddStringToObject(json, "name", game.name.c_str());
		cJSON_AddStringToObject(json, "path", game.path.c_str());
		// What's still at its default is left out, which keeps the file small and quick to read.
		const auto add = [&](const char *key, double value) {
			if (value != 0)
				cJSON_AddNumberToObject(json, key, value);
		};
		add("title_id", game.title_id);
		add("disc", game.disc);
		add("disc_count", game.disc_count);
		add("size", static_cast<double>(game.size_bytes));
		add("last_played", static_cast<double>(game.last_played));
		add("play_minutes", game.play_minutes);
		if (game.favorite)
			cJSON_AddTrueToObject(json, "favorite");
		if (away)
			cJSON_AddTrueToObject(json, "away");
		cJSON_AddItemToArray(array, json);
	}
}

void keep_what_was_known(Game &game, const Game &known)
{
	game.last_played = known.last_played;
	game.play_minutes = known.play_minutes;
	game.favorite = known.favorite;
	if (game.size_bytes == 0)
		game.size_bytes = known.size_bytes;
}

uint64_t identity(const Game &game)
{
	return static_cast<uint64_t>(game.title_id) << 8 | game.disc;
}

std::string key(const Game &game)
{
	return std::to_string(identity(game)) + " " + game.path;
}

} // namespace

SavedLibrary parse_library(std::string_view text)
{
	SavedLibrary library;
	if (text.size() > LIBRARY_BYTES_MAX)
		return library;
	const Json json(cJSON_ParseWithLength(text.data(), text.size()));
	const cJSON *item = nullptr;
	cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json.get(), "games"))
	{
		Game game;
		if (!read_game(item, game))
			continue;
		const bool away = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "away"));
		(away ? library.away : library.games).push_back(std::move(game));
	}
	return library;
}

std::string write_library(const SavedLibrary &library)
{
	const Json json(cJSON_CreateObject());
	cJSON_AddNumberToObject(json.get(), "version", 1);
	cJSON *const games = cJSON_AddArrayToObject(json.get(), "games");
	add_games(games, library.games, false);
	add_games(games, library.away, true);
	const std::unique_ptr<char, void (*)(void *)> text(cJSON_PrintUnformatted(json.get()), cJSON_free);
	return text ? std::string(text.get()) + "\n" : std::string();
}

SavedLibrary merge_library(std::vector<Game> scanned, const SavedLibrary &known)
{
	std::vector<const Game *> missing;
	// By path and identity, as another game may have taken the folder of one that's away.
	std::unordered_map<std::string, const Game *> unmatched;
	for (const std::vector<Game> *const games : { &known.games, &known.away }) {
		for (const Game &game : *games)
			unmatched.emplace(key(game), &game);
	}
	std::vector<Game *> fresh;
	for (Game &game : scanned) {
		const auto found = unmatched.find(key(game));
		if (found == unmatched.end()) {
			fresh.push_back(&game);
			continue;
		}
		keep_what_was_known(game, *found->second);
		unmatched.erase(found);
	}
	for (const auto &[name, game] : unmatched)
		missing.push_back(game);
	std::sort(missing.begin(), missing.end(), [](const Game *a, const Game *b) { return a->path < b->path; });

	std::unordered_map<uint64_t, int> missing_count, fresh_count;
	for (const Game *const game : missing)
		missing_count[identity(*game)]++;
	for (const Game *const game : fresh)
		fresh_count[identity(*game)]++;
	SavedLibrary library;
	for (const Game *const game : missing) {
		const uint64_t id = identity(*game);
		if (game->title_id != 0 && missing_count[id] == 1 && fresh_count[id] == 1) {
			Game &moved = **std::find_if(fresh.begin(), fresh.end(), [&](const Game *g) { return identity(*g) == id; });
			keep_what_was_known(moved, *game);
		} else if (game->favorite || game->last_played || game->play_minutes) {
			// With nothing to remember, a game that's gone is just gone.
			library.away.push_back(*game);
		}
	}
	library.games = std::move(scanned);
	return library;
}

bool save_file(const std::string &path, std::string_view text)
{
	const std::string part = path + ".part";
	FILE *const file = fopen(part.c_str(), "wb");
	if (!file)
		return false;
	bool written = fwrite(text.data(), 1, text.size(), file) == text.size() && fflush(file) == 0 && fsync(fileno(file)) == 0;
	written = fclose(file) == 0 && written;
	if (written && rename(part.c_str(), path.c_str()) == 0)
		return true;
	(void)remove(part.c_str());
	return false;
}

std::string load_file(const std::string &path, size_t bytes_max)
{
	FILE *const file = fopen(path.c_str(), "rb");
	if (!file)
		return {};
	std::string text;
	char buffer[16 * 1024];
	size_t count;
	while (text.size() <= bytes_max && (count = fread(buffer, 1, sizeof buffer, file)) > 0)
		text.append(buffer, count);
	fclose(file);
	return text.size() <= bytes_max ? text : std::string();
}

} // namespace x360
