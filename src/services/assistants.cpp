// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/assistants.h"

#include <algorithm>
#include <cJSON.h>
#include <iterator>
#include <memory>

namespace x360 {
namespace {

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

// With no line's end in it, as cJSON escapes those.
std::string printed(const Json &json)
{
	const std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_PrintUnformatted(json.get()), cJSON_free);
	return text ? text.get() : "";
}

} // namespace

std::string downloads_json(const std::vector<Download> &downloads)
{
	constexpr const char *STATES[] = { "waiting", "running", "trying_again", "paused", "failed", "done" };
	constexpr const char *ERRORS[] = { "", "network", "no_space", "already_there", "damaged", "storage", "server" };
	static_assert(std::size(STATES) == Download::Done + 1 && std::size(ERRORS) == Download::Server + 1);
	const Json json(cJSON_CreateArray(), cJSON_Delete);
	for (const Download &download : downloads) {
		cJSON *const one = cJSON_CreateObject();
		cJSON_AddStringToObject(one, "id", download.game.id.c_str());
		cJSON_AddStringToObject(one, "name", download.game.name.c_str());
		cJSON_AddStringToObject(one, "state", STATES[download.state]);
		if (download.error != Download::None)
			cJSON_AddStringToObject(one, "why", ERRORS[download.error]);
		cJSON_AddNumberToObject(one, "done", static_cast<double>(download.done));
		cJSON_AddNumberToObject(one, "total", static_cast<double>(download.total));
		cJSON_AddNumberToObject(one, "bytes_a_second", download.speed);
		cJSON_AddItemToArray(json.get(), one);
	}
	return printed(json);
}

std::string found_json(const Shelf &shelf, std::string_view query)
{
	constexpr size_t FOUND_MAX = 50;
	const std::vector<uint32_t> found = pick_from_shelf(shelf, std::vector<bool>(shelf.games.size()), query, SortOrder::Name, false);
	const Json json(cJSON_CreateObject(), cJSON_Delete);
	cJSON_AddNumberToObject(json.get(), "total", static_cast<double>(found.size()));
	cJSON *const games = cJSON_AddArrayToObject(json.get(), "games");
	for (size_t i = 0; i < std::min(found.size(), FOUND_MAX); i++) {
		const ServerGame &game = shelf.source(found[i]);
		cJSON *const one = cJSON_CreateObject();
		cJSON_AddStringToObject(one, "id", game.id.c_str());
		cJSON_AddStringToObject(one, "name", game.name.c_str());
		cJSON_AddStringToObject(one, "system", game.system.c_str());
		cJSON_AddNumberToObject(one, "bytes", static_cast<double>(game.bytes));
		cJSON_AddItemToArray(games, one);
	}
	return printed(json);
}

std::string with_value(const std::string &text, std::string_view name, const std::string &value)
{
	const Json json(cJSON_Parse(text.c_str()), cJSON_Delete);
	Json wanted(cJSON_Parse(value.c_str()), cJSON_Delete);
	cJSON *parent = json.get();
	for (size_t dot; parent && (dot = name.find('.')) != name.npos; name.remove_prefix(dot + 1))
		parent = cJSON_GetObjectItemCaseSensitive(parent, std::string(name.substr(0, dot)).c_str());
	const std::string last(name);
	const cJSON *const now = cJSON_GetObjectItemCaseSensitive(parent, last.c_str());
	const bool same = (cJSON_IsBool(now) && cJSON_IsBool(wanted.get())) || (cJSON_IsNumber(now) && cJSON_IsNumber(wanted.get()))
		|| (cJSON_IsString(now) && cJSON_IsString(wanted.get()));
	if (!same || !cJSON_ReplaceItemInObjectCaseSensitive(parent, last.c_str(), wanted.get()))
		return "";
	(void)wanted.release();
	return printed(json);
}

std::string refusal(const char *why)
{
	const Json json(cJSON_CreateObject(), cJSON_Delete);
	cJSON_AddStringToObject(json.get(), "error", why);
	return printed(json);
}

} // namespace x360
