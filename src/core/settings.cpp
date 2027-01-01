// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/settings.h"

#include <cJSON.h>
#include <cstring>
#include <iterator>
#include <memory>

#include "core/clock.h"
#include "core/game_server.h"
#include "core/kept_file.h"

namespace x360 {
namespace {

struct DeleteJson {
	void operator()(cJSON *json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, DeleteJson>;

constexpr size_t LANGUAGE_BYTES_MAX = 16, SERVERS_MAX = 16, PLUGINS_ON_MAX = 32;

// In each enum's order.
constexpr const char *LAYOUTS[] = { "covers", "mosaic", "showcase", "list" };
constexpr const char *SIZES[] = { "small", "medium", "large" };
constexpr const char *SORTS[] = { "name", "last_played", "play_time", "size" };
constexpr const char *SIDES[] = { "recent", "favorites", "most_played" };

template <typename Value, size_t N> void read(const cJSON *json, const char *key, const char *const (&names)[N], Value &value)
{
	const cJSON *const item = cJSON_GetObjectItemCaseSensitive(json, key);
	for (size_t i = 0; cJSON_IsString(item) && i < N; i++) {
		if (std::string_view(item->valuestring) == names[i])
			value = static_cast<Value>(i);
	}
}

void read(const cJSON *json, const char *key, bool &value)
{
	const cJSON *const item = cJSON_GetObjectItemCaseSensitive(json, key);
	if (cJSON_IsBool(item))
		value = cJSON_IsTrue(item);
}

} // namespace

Settings parse_settings(std::string_view text)
{
	Settings settings;
	const Json json(cJSON_ParseWithLength(text.data(), text.size()));
	const cJSON *const games = cJSON_GetObjectItemCaseSensitive(json.get(), "games");
	read(games, "layout", LAYOUTS, settings.layout);
	read(games, "size", SIZES, settings.size);
	read(games, "sort", SORTS, settings.sort);
	read(games, "reversed", settings.reversed);
	read(games, "favorites_first", settings.favorites_first);
	read(games, "show_names", settings.show_names);
	read(games, "by_platform", settings.by_platform);
	read(cJSON_GetObjectItemCaseSensitive(json.get(), "home"), "side", SIDES, settings.home_side);
	const cJSON *const apps = cJSON_GetObjectItemCaseSensitive(json.get(), "apps");
	read(apps, "list", settings.apps_list);
	read(apps, "sort", SORTS, settings.apps_sort);
	const cJSON *const files = cJSON_GetObjectItemCaseSensitive(json.get(), "files");
	read(files, "by_folder", settings.files_by_folder);
	read(files, "by_name", settings.files_by_name);
	read(files, "system_partitions", settings.system_partitions);
	const cJSON *const language = cJSON_GetObjectItemCaseSensitive(json.get(), "language");
	if (cJSON_IsString(language) && strlen(language->valuestring) <= LANGUAGE_BYTES_MAX)
		settings.language = language->valuestring;
	read(json.get(), "ftp", settings.ftp);
	read(json.get(), "check_updates", settings.check_updates);
	read(json.get(), "auto_update", settings.auto_update);
	read(json.get(), "set_clock", settings.set_clock);
	read(json.get(), "assistants", settings.assistants);
	const cJSON *const zone = cJSON_GetObjectItemCaseSensitive(json.get(), "time_zone");
	if (cJSON_IsNumber(zone) && is_time_zone(zone->valueint))
		settings.time_zone = zone->valueint;
	if (const cJSON *const covers = cJSON_GetObjectItemCaseSensitive(json.get(), "covers"); cJSON_IsString(covers) && *covers->valuestring)
		settings.covers = server_url(covers->valuestring);
	const cJSON *server;
	cJSON_ArrayForEach(server, cJSON_GetObjectItemCaseSensitive(json.get(), "servers")) {
		const std::string url = cJSON_IsString(server) ? server_url(server->valuestring) : "";
		if (!url.empty() && settings.servers.size() < SERVERS_MAX)
			settings.servers.push_back(url);
	}
	const cJSON *plugin;
	cJSON_ArrayForEach(plugin, cJSON_GetObjectItemCaseSensitive(json.get(), "plugins_on")) {
		if (cJSON_IsString(plugin) && settings.plugins_on.size() < PLUGINS_ON_MAX)
			settings.plugins_on.push_back(plugin->valuestring);
	}
	return settings;
}

std::string write_settings(const Settings &settings)
{
	const Json json(cJSON_CreateObject());
	cJSON_AddNumberToObject(json.get(), "version", KEPT_VERSION);
	cJSON *const games = cJSON_AddObjectToObject(json.get(), "games");
	cJSON_AddStringToObject(games, "layout", LAYOUTS[static_cast<int>(settings.layout)]);
	cJSON_AddStringToObject(games, "size", SIZES[static_cast<int>(settings.size)]);
	cJSON_AddStringToObject(games, "sort", SORTS[static_cast<int>(settings.sort)]);
	cJSON_AddBoolToObject(games, "reversed", settings.reversed);
	cJSON_AddBoolToObject(games, "favorites_first", settings.favorites_first);
	cJSON_AddBoolToObject(games, "show_names", settings.show_names);
	cJSON_AddBoolToObject(games, "by_platform", settings.by_platform);
	cJSON_AddStringToObject(cJSON_AddObjectToObject(json.get(), "home"), "side", SIDES[static_cast<int>(settings.home_side)]);
	cJSON *const apps = cJSON_AddObjectToObject(json.get(), "apps");
	cJSON_AddBoolToObject(apps, "list", settings.apps_list);
	cJSON_AddStringToObject(apps, "sort", SORTS[static_cast<int>(settings.apps_sort)]);
	cJSON *const files = cJSON_AddObjectToObject(json.get(), "files");
	cJSON_AddBoolToObject(files, "by_folder", settings.files_by_folder);
	cJSON_AddBoolToObject(files, "by_name", settings.files_by_name);
	cJSON_AddBoolToObject(files, "system_partitions", settings.system_partitions);
	if (!settings.covers.empty())
		cJSON_AddStringToObject(json.get(), "covers", settings.covers.c_str());
	cJSON *const servers = cJSON_AddArrayToObject(json.get(), "servers");
	for (const std::string &server : settings.servers)
		cJSON_AddItemToArray(servers, cJSON_CreateString(server.c_str()));
	cJSON *const plugins = cJSON_AddArrayToObject(json.get(), "plugins_on");
	for (const std::string &plugin : settings.plugins_on)
		cJSON_AddItemToArray(plugins, cJSON_CreateString(plugin.c_str()));
	cJSON_AddStringToObject(json.get(), "language", settings.language.c_str());
	cJSON_AddBoolToObject(json.get(), "ftp", settings.ftp);
	cJSON_AddBoolToObject(json.get(), "check_updates", settings.check_updates);
	cJSON_AddBoolToObject(json.get(), "auto_update", settings.auto_update);
	cJSON_AddBoolToObject(json.get(), "set_clock", settings.set_clock);
	cJSON_AddBoolToObject(json.get(), "assistants", settings.assistants);
	if (settings.time_zone != Settings::CONSOLES_ZONE)
		cJSON_AddNumberToObject(json.get(), "time_zone", settings.time_zone);
	const std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_Print(json.get()), cJSON_free);
	return text ? text.get() : "";
}

} // namespace x360
