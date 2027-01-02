// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/game_server.h"

#include <algorithm>
#include <cJSON.h>
#include <cstdlib>
#include <memory>

#include "core/files.h"

namespace x360 {
namespace {

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

constexpr size_t GAMES_MAX = 10000, FILES_MAX = 20000, TEXT_MAX = 200;
constexpr uint64_t FILE_BYTES_MAX = 0xFFFFFFFF; // FATX's

Json parse(std::string_view text) { return { cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete }; }

std::string text_of(const cJSON *object, const char *name)
{
	const cJSON *const value = cJSON_GetObjectItemCaseSensitive(object, name);
	return cJSON_IsString(value) ? value->valuestring : "";
}

// Negative if it isn't one.
double number_of(const cJSON *object, const char *name)
{
	const cJSON *const value = cJSON_GetObjectItemCaseSensitive(object, name);
	return cJSON_IsNumber(value) ? value->valuedouble : -1;
}

bool is_hex(std::string_view text, size_t digits, bool capitals)
{
	return text.size() == digits && std::all_of(text.begin(), text.end(), [&](char c) { return (c >= '0' && c <= '9') || (capitals ? c >= 'A' && c <= 'F' : c >= 'a' && c <= 'f'); });
}

std::vector<std::string_view> parts_of(std::string_view path)
{
	std::vector<std::string_view> parts;
	for (size_t at = 0; at <= path.size();) {
		const size_t end = std::min(path.find('/', at), path.size());
		parts.push_back(path.substr(at, end - at));
		at = end + 1;
	}
	return parts;
}

// Only where games go, and never another profile's saves or what's the system's.
bool is_game_path(std::string_view path)
{
	// The first is what some discs install for the game's other disc to play.
	constexpr std::string_view KINDS[] = { "00000002", "00004000", "00005000", "00007000", "000D0000" };
	const std::vector<std::string_view> parts = parts_of(path);
	if (parts.size() < 3 || !std::all_of(parts.begin(), parts.end(), is_file_name))
		return false;
	if (parts[0] == "Games" || parts[0] == "Roms")
		return true;
	return parts[0] == "Content" && parts.size() >= 5 && parts[1] == "0000000000000000" && is_hex(parts[2], 8, true)
		&& std::find(std::begin(KINDS), std::end(KINDS), parts[3]) != std::end(KINDS);
}

} // namespace

std::optional<ServerIndex> parse_server(std::string_view text)
{
	const Json json = parse(text);
	const cJSON *const games = cJSON_GetObjectItemCaseSensitive(json.get(), "games");
	if (text_of(json.get(), "format") != "xtreme360-games-1" || !cJSON_IsArray(games))
		return std::nullopt;
	ServerIndex index;
	index.name = text_of(json.get(), "name").substr(0, TEXT_MAX);
	index.streaming = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json.get(), "streaming"));
	index.saves = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json.get(), "saves"));
	const cJSON *item;
	cJSON_ArrayForEach(item, games) {
		const double bytes = number_of(item, "size");
		ServerGame game = { text_of(item, "id"), text_of(item, "name"), text_of(item, "system"), 0, text_of(item, "files") };
		const bool good = is_file_name(game.id) && !game.name.empty() && game.name.size() <= TEXT_MAX && bytes >= 0 && bytes < 1e13 && !game.files.empty()
			&& game.files.size() <= TEXT_MAX && !game.files.contains("//") && !game.files.contains("..");
		if (!good)
			continue;
		game.bytes = static_cast<uint64_t>(bytes);
		game.streaming = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(item, "streaming"));
		if (const std::string path = text_of(item, "path"); path.size() <= TEXT_MAX && is_game_path(path))
			game.path = path;
		if (const std::string title = text_of(item, "title"); is_hex(title, 8, true))
			game.title_id = static_cast<uint32_t>(strtoul(title.c_str(), nullptr, 16));
		index.games.push_back(std::move(game));
		if (index.games.size() == GAMES_MAX)
			break;
	}
	index.games.shrink_to_fit();
	return index;
}

std::optional<std::vector<ServerFile>> parse_server_files(std::string_view text)
{
	const Json json = parse(text);
	std::vector<ServerFile> files;
	const cJSON *item, *block;
	if (number_of(json.get(), "block") != static_cast<double>(SERVER_BLOCK))
		return std::nullopt;
	cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json.get(), "files")) {
		const double bytes = number_of(item, "size");
		ServerFile file = { text_of(item, "path"), 0, {} };
		if (!is_game_path(file.path) || bytes < 0 || bytes > static_cast<double>(FILE_BYTES_MAX) || files.size() == FILES_MAX)
			return std::nullopt;
		file.bytes = static_cast<uint64_t>(bytes);
		cJSON_ArrayForEach(block, cJSON_GetObjectItemCaseSensitive(item, "blocks")) {
			if (!cJSON_IsString(block) || !is_hex(block->valuestring, 64, false))
				return std::nullopt;
			file.blocks.push_back(block->valuestring);
		}
		if (file.blocks.size() != (file.bytes + SERVER_BLOCK - 1) / SERVER_BLOCK)
			return std::nullopt;
		files.push_back(std::move(file));
	}
	return files.empty() ? std::nullopt : std::optional(std::move(files));
}

std::string server_url(std::string_view typed)
{
	std::string url(typed);
	std::erase(url, ' ');
	if (!url.starts_with("http://") && !url.starts_with("https://"))
		url = "http://" + url;
	const size_t host = url.find("//") + 2;
	if (host >= url.size() || url[host] == '/' || url.find("://", host) != std::string::npos || !std::all_of(url.begin(), url.end(), [](char c) { return c > ' ' && c < 0x7F; }))
		return {};
	return url.ends_with('/') ? url : url + "/";
}

std::string shown_url(const std::string &url)
{
	const size_t host = url.find("//") + 2, at = url.find('@'), end = url.find('/', host);
	return url.substr(at != std::string::npos && at < end ? at + 1 : host, std::string::npos);
}

std::string url_of(const std::string &server, std::string_view path)
{
	constexpr char DIGITS[] = "0123456789ABCDEF";
	std::string url = server;
	for (const char c : path) {
		const auto byte = static_cast<uint8_t>(c);
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::string_view("-_.~/").contains(c))
			url += c;
		else
			url += { '%', DIGITS[byte >> 4], DIGITS[byte & 15] };
	}
	return url;
}

} // namespace x360
