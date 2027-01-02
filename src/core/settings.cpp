// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/settings.h"

#include <cJSON.h>
#include <cstring>
#include <iterator>
#include <memory>

#include "core/clock.h"
#include "core/cover_address.h"
#include "core/game_server.h"
#include "core/kept_file.h"
#include "core/pin.h"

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
constexpr const char *SHOWN[] = { "all", "here", "servers", "coming" };
constexpr const char *STYLES[] = { "off", "soft", "tactile", "deep" };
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

int fan_for(int wanted, float hottest, bool &resting)
{
	constexpr float TOO_HOT = 80, COOL = 70;
	resting = wanted && hottest > (resting ? COOL : TOO_HOT);
	return resting ? 0 : wanted;
}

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
	read(games, "shown", SHOWN, settings.games_shown);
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
	read(json.get(), "hide_private", settings.hide_private);
	read(json.get(), "set_clock", settings.set_clock);
	read(json.get(), "assistants", settings.assistants);
	read(json.get(), "save_backup", settings.save_backup);
	read(json.get(), "sounds", STYLES, settings.sounds);
	read(json.get(), "large_text", settings.large_text);
	read(json.get(), "high_contrast", settings.high_contrast);
	read(json.get(), "less_motion", settings.less_motion);
	read(json.get(), "safe_colors", settings.safe_colors);
	const cJSON *const pin = cJSON_GetObjectItemCaseSensitive(json.get(), "kids_pin");
	if (cJSON_IsString(pin) && is_locked_pin(pin->valuestring))
		settings.kids_pin = pin->valuestring;
	// Without one there would be no way out.
	read(json.get(), "kids", settings.kids);
	settings.kids = settings.kids && !settings.kids_pin.empty();
	const cJSON *const fan = cJSON_GetObjectItemCaseSensitive(json.get(), "fan");
	if (cJSON_IsNumber(fan) && fan->valueint >= FAN_LEAST && fan->valueint <= FAN_MOST && fan->valueint % FAN_STEP == 0)
		settings.fan = fan->valueint;
	const cJSON *const sectors = cJSON_GetObjectItemCaseSensitive(json.get(), "bad_sectors");
	if (cJSON_IsNumber(sectors) && sectors->valueint > 0)
		settings.bad_sectors = sectors->valueint;
	const cJSON *const zone = cJSON_GetObjectItemCaseSensitive(json.get(), "time_zone");
	if (cJSON_IsNumber(zone) && is_time_zone(zone->valueint))
		settings.time_zone = zone->valueint;
	const auto add_covers = [&](const cJSON *address) {
		const std::string url = cJSON_IsString(address) && *address->valuestring ? covers_url(address->valuestring) : "";
		if (!url.empty() && settings.covers.size() < COVERS_ADDRESSES_MAX)
			settings.covers.push_back(url);
	};
	// Versions before there could be more know only the first.
	add_covers(cJSON_GetObjectItemCaseSensitive(json.get(), "covers"));
	const cJSON *more;
	cJSON_ArrayForEach(more, cJSON_GetObjectItemCaseSensitive(json.get(), "more_covers"))
		add_covers(more);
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
	const cJSON *const seen = cJSON_GetObjectItemCaseSensitive(json.get(), "news_seen");
	if (cJSON_IsString(seen) && strlen(seen->valuestring) <= LANGUAGE_BYTES_MAX)
		settings.news_seen = seen->valuestring;
	return settings;
}

std::string write_settings(const Settings &settings)
{
	const Json json(cJSON_CreateObject());
	cJSON_AddNumberToObject(json.get(), "version", KEPT_VERSION);
	cJSON_AddStringToObject(json.get(), "news_seen", settings.news_seen.c_str());
	cJSON_AddBoolToObject(json.get(), "save_backup", settings.save_backup);
	cJSON_AddNumberToObject(json.get(), "bad_sectors", settings.bad_sectors);
	cJSON *const games = cJSON_AddObjectToObject(json.get(), "games");
	cJSON_AddStringToObject(games, "layout", LAYOUTS[static_cast<int>(settings.layout)]);
	cJSON_AddStringToObject(games, "size", SIZES[static_cast<int>(settings.size)]);
	cJSON_AddStringToObject(games, "sort", SORTS[static_cast<int>(settings.sort)]);
	cJSON_AddBoolToObject(games, "reversed", settings.reversed);
	cJSON_AddBoolToObject(games, "favorites_first", settings.favorites_first);
	cJSON_AddBoolToObject(games, "show_names", settings.show_names);
	cJSON_AddBoolToObject(games, "by_platform", settings.by_platform);
	cJSON_AddStringToObject(games, "shown", SHOWN[static_cast<int>(settings.games_shown)]);
	cJSON_AddStringToObject(cJSON_AddObjectToObject(json.get(), "home"), "side", SIDES[static_cast<int>(settings.home_side)]);
	cJSON *const apps = cJSON_AddObjectToObject(json.get(), "apps");
	cJSON_AddBoolToObject(apps, "list", settings.apps_list);
	cJSON_AddStringToObject(apps, "sort", SORTS[static_cast<int>(settings.apps_sort)]);
	cJSON *const files = cJSON_AddObjectToObject(json.get(), "files");
	cJSON_AddBoolToObject(files, "by_folder", settings.files_by_folder);
	cJSON_AddBoolToObject(files, "by_name", settings.files_by_name);
	cJSON_AddBoolToObject(files, "system_partitions", settings.system_partitions);
	if (!settings.covers.empty())
		cJSON_AddStringToObject(json.get(), "covers", settings.covers[0].c_str());
	cJSON *const more_covers = cJSON_AddArrayToObject(json.get(), "more_covers");
	for (size_t i = 1; i < settings.covers.size(); i++)
		cJSON_AddItemToArray(more_covers, cJSON_CreateString(settings.covers[i].c_str()));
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
	cJSON_AddBoolToObject(json.get(), "hide_private", settings.hide_private);
	cJSON_AddBoolToObject(json.get(), "set_clock", settings.set_clock);
	cJSON_AddBoolToObject(json.get(), "assistants", settings.assistants);
	cJSON_AddStringToObject(json.get(), "sounds", STYLES[static_cast<int>(settings.sounds)]);
	cJSON_AddNumberToObject(json.get(), "fan", settings.fan);
	cJSON_AddBoolToObject(json.get(), "large_text", settings.large_text);
	cJSON_AddBoolToObject(json.get(), "high_contrast", settings.high_contrast);
	cJSON_AddBoolToObject(json.get(), "less_motion", settings.less_motion);
	cJSON_AddBoolToObject(json.get(), "safe_colors", settings.safe_colors);
	cJSON_AddBoolToObject(json.get(), "kids", settings.kids);
	if (!settings.kids_pin.empty())
		cJSON_AddStringToObject(json.get(), "kids_pin", settings.kids_pin.c_str());
	if (settings.time_zone != Settings::CONSOLES_ZONE)
		cJSON_AddNumberToObject(json.get(), "time_zone", settings.time_zone);
	const std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_Print(json.get()), cJSON_free);
	return text ? text.get() : "";
}

} // namespace x360
