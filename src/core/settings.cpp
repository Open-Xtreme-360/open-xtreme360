// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/settings.h"

#include <cJSON.h>
#include <iterator>
#include <memory>

namespace x360 {
namespace {

struct DeleteJson {
	void operator()(cJSON *json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, DeleteJson>;

// In each enum's order.
constexpr const char *LAYOUTS[] = { "covers", "mosaic", "showcase", "list" };
constexpr const char *SIZES[] = { "small", "medium", "large" };
constexpr const char *SORTS[] = { "name", "last_played", "play_time", "size" };

template <typename Value, size_t N> void read(const cJSON *json, const char *key, const char *const (&names)[N], Value &value)
{
	const cJSON *const item = cJSON_GetObjectItemCaseSensitive(json, key);
	for (size_t i = 0; cJSON_IsString(item) && i < N; i++) {
		if (std::string_view(item->valuestring) == names[i])
			value = static_cast<Value>(i);
	}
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
	settings.reversed = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(games, "reversed"));
	settings.favorites_first = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(games, "favorites_first"));
	return settings;
}

std::string write_settings(const Settings &settings)
{
	const Json json(cJSON_CreateObject());
	cJSON *const games = cJSON_AddObjectToObject(json.get(), "games");
	cJSON_AddStringToObject(games, "layout", LAYOUTS[static_cast<int>(settings.layout)]);
	cJSON_AddStringToObject(games, "size", SIZES[static_cast<int>(settings.size)]);
	cJSON_AddStringToObject(games, "sort", SORTS[static_cast<int>(settings.sort)]);
	cJSON_AddBoolToObject(games, "reversed", settings.reversed);
	cJSON_AddBoolToObject(games, "favorites_first", settings.favorites_first);
	const std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_Print(json.get()), cJSON_free);
	return text ? text.get() : "";
}

} // namespace x360
