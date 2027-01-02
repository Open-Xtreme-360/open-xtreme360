// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/plugin.h"

#include <algorithm>
#include <cJSON.h>
#include <memory>

#include "core/files.h"
#include "services/updater.h"

namespace x360 {
namespace {

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

constexpr size_t FILES_MAX = 32, STEPS_MAX = 6, SYSTEMS_MAX = 32, OPENS_MAX = 32, ID_MAX = 32;
constexpr size_t NAME_MAX_FATX = 42;
constexpr uint64_t FILE_BYTES_MAX = 32 * 1024 * 1024, BYTES_MAX = 128 * 1024 * 1024;

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_small(char c) { return c >= 'a' && c <= 'z'; }
bool is_letter(char c) { return is_small(c) || (c >= 'A' && c <= 'Z'); }

std::string text_of(const cJSON *object, const char *name)
{
	const cJSON *const value = cJSON_GetObjectItemCaseSensitive(object, name);
	return cJSON_IsString(value) ? value->valuestring : "";
}

// In the plug-in's own folder, and not the description that says whether it's whole.
bool is_plugin_file(const std::string &name)
{
	return !name.empty() && name.size() <= NAME_MAX_FATX && !name.starts_with('.') && !name.ends_with('.') && name != "plugin.json"
		&& std::all_of(name.begin(), name.end(), [](char c) { return is_letter(c) || is_digit(c) || c == '.' || c == '-' || c == '_'; });
}

bool is_id(const std::string &id)
{
	return !id.empty() && id.size() <= ID_MAX && std::all_of(id.begin(), id.end(), [](char c) { return is_small(c) || is_digit(c) || c == '-'; });
}

// Languages and their texts; empty without English.
std::map<std::string, std::string> texts_of(const cJSON *object, const char *name)
{
	std::map<std::string, std::string> texts;
	const cJSON *text;
	cJSON_ArrayForEach(text, cJSON_GetObjectItemCaseSensitive(object, name)) {
		if (cJSON_IsString(text) && *text->valuestring)
			texts[text->string] = text->valuestring;
	}
	return texts.contains("en") ? texts : std::map<std::string, std::string>();
}

std::optional<Plugin> read_plugin(const cJSON *json)
{
	Plugin plugin;
	plugin.id = text_of(json, "id");
	plugin.version = text_of(json, "version");
	plugin.author = text_of(json, "author");
	plugin.license = text_of(json, "license");
	plugin.launcher = text_of(json, "launcher");
	plugin.names = texts_of(json, "name");
	plugin.notes = texts_of(json, "note");
	const cJSON *language;
	cJSON_ArrayForEach(language, cJSON_GetObjectItemCaseSensitive(json, "help")) {
		const cJSON *step;
		cJSON_ArrayForEach(step, language) {
			if (cJSON_IsString(step) && *step->valuestring && plugin.steps[language->string].size() < STEPS_MAX)
				plugin.steps[language->string].push_back(step->valuestring);
		}
	}
	plugin.program = text_of(json, "program");
	plugin.resident = text_of(json, "resident");
	plugin.url = text_of(json, "url");
	if (!is_id(plugin.id) || !parse_version(plugin.version) || !parse_version(plugin.launcher) || plugin.names.empty() || plugin.notes.empty())
		return std::nullopt;

	const cJSON *item;
	cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json, "files")) {
		const double bytes = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(item, "size"));
		PluginFile file = { text_of(item, "name"), text_of(item, "sha256"), 0 };
		if (!is_plugin_file(file.name) || file.sha256.size() != 64 || !(bytes >= 1 && bytes <= static_cast<double>(FILE_BYTES_MAX))
			|| plugin.files.size() == FILES_MAX)
			return std::nullopt;
		file.bytes = static_cast<uint64_t>(bytes);
		plugin.files.push_back(std::move(file));
	}
	const auto has = [&](const std::string &name) { return plugin.file(name) != nullptr; };
	cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json, "systems")) {
		RomSystem system = { text_of(item, "name"), {}, text_of(item, "program") };
		const cJSON *extension;
		cJSON_ArrayForEach(extension, cJSON_GetObjectItemCaseSensitive(item, "extensions")) {
			const std::string text = cJSON_IsString(extension) ? extension->valuestring : "";
			if (!is_id(text))
				return std::nullopt;
			system.extensions.push_back(text);
		}
		if (system.name.empty() || system.extensions.empty() || !has(system.program) || plugin.systems.size() == SYSTEMS_MAX)
			return std::nullopt;
		plugin.systems.push_back(std::move(system));
	}
	cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json, "opens")) {
		const std::string text = cJSON_IsString(item) ? item->valuestring : "";
		if (!is_id(text) || plugin.opens.size() == OPENS_MAX)
			return std::nullopt;
		plugin.opens.push_back(text);
	}
	if (!plugin.opens.empty() && plugin.program.empty())
		return std::nullopt;
	if ((!plugin.program.empty() && !has(plugin.program)) || (!plugin.resident.empty() && !has(plugin.resident))
		|| (plugin.program.empty() && plugin.resident.empty() && plugin.systems.empty()) || plugin.bytes() > BYTES_MAX)
		return std::nullopt;
	const std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_Print(json), cJSON_free);
	plugin.json = text ? text.get() : "";
	return plugin;
}

std::optional<FreeGame> read_free_game(const cJSON *json)
{
	constexpr size_t TEXT_MAX = 64, ADDRESS_MAX = 300;
	FreeGame game = { text_of(json, "id"), text_of(json, "name"), text_of(json, "author"), text_of(json, "license"), text_of(json, "source"), text_of(json, "system"),
		texts_of(json, "note"), { text_of(json, "file"), text_of(json, "sha256"), 0 }, text_of(json, "url") };
	const double bytes = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(json, "size"));
	// Who made it, under what license and where it's from are always told.
	for (const std::string *const text : { &game.name, &game.author, &game.license }) {
		if (text->empty() || text->size() > TEXT_MAX)
			return std::nullopt;
	}
	for (const std::string *const address : { &game.source, &game.url }) {
		if (!address->starts_with("https://") || address->size() > ADDRESS_MAX)
			return std::nullopt;
	}
	if (!is_id(game.id) || game.notes.empty() || !is_file_name(game.system) || !is_file_name(game.file.name) || game.file.name.size() > NAME_MAX_FATX
		|| game.file.sha256.size() != 64 || !(bytes >= 1 && bytes <= static_cast<double>(FILE_BYTES_MAX)))
		return std::nullopt;
	game.file.bytes = static_cast<uint64_t>(bytes);
	return game;
}

const std::string &in_language(const std::map<std::string, std::string> &texts, const std::string &language)
{
	const auto found = texts.find(language);
	return found == texts.end() ? texts.at("en") : found->second;
}

} // namespace

uint64_t Plugin::bytes() const
{
	uint64_t all = 0;
	for (const PluginFile &file : files)
		all += file.bytes;
	return all;
}

const PluginFile *Plugin::file(const std::string &name) const
{
	const auto found = std::find_if(files.begin(), files.end(), [&](const PluginFile &file) { return file.name == name; });
	return found == files.end() ? nullptr : &*found;
}

bool Plugin::can_open(std::string_view file_name) const
{
	const size_t dot = file_name.rfind('.');
	if (dot == std::string_view::npos || dot == 0)
		return false;
	const std::string_view end = file_name.substr(dot + 1);
	return std::any_of(opens.begin(), opens.end(), [&](const std::string &one) {
		return std::equal(one.begin(), one.end(), end.begin(), end.end(), [](char a, char b) { return a == (b >= 'A' && b <= 'Z' ? b + 'a' - 'A' : b); });
	});
}

const std::string &Plugin::name(const std::string &language) const { return in_language(names, language); }
const std::string &Plugin::note(const std::string &language) const { return in_language(notes, language); }

const std::string &FreeGame::note(const std::string &language) const { return in_language(notes, language); }

const std::vector<std::string> &Plugin::how_to_use(const std::string &language) const
{
	static const std::vector<std::string> NONE;
	auto found = steps.find(language);
	if (found == steps.end())
		found = steps.find("en");
	return found == steps.end() ? NONE : found->second;
}

std::optional<Plugin> parse_plugin(std::string_view text)
{
	const Json json(cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete);
	return read_plugin(json.get());
}

Game plugin_face(const Plugin &plugin)
{
	return { .kind = GameKind::Folder, .name = plugin.id, .path = std::string(PLUGINS_FOLDER) + "/" + plugin.id + "/plugin.json" };
}

std::optional<Catalog> parse_catalog(std::string_view text)
{
	const Json json(cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete);
	const double number = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(json.get(), "number"));
	// The name, so that nothing else signed with the same key passes for it.
	if (text_of(json.get(), "app") != "xtreme360-plugins" || !(number >= 1 && number <= UINT32_MAX))
		return std::nullopt;
	Catalog catalog = { static_cast<uint32_t>(number), {}, {} };
	const cJSON *item;
	cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json.get(), "plugins")) {
		// One from the future, that this launcher doesn't understand, doesn't hide the others.
		auto plugin = read_plugin(item);
		if (plugin && plugin->url.starts_with("https://") && plugin->url.ends_with('/'))
			catalog.plugins.push_back(std::move(*plugin));
	}
	cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json.get(), "games")) {
		if (auto game = read_free_game(item))
			catalog.games.push_back(std::move(*game));
	}
	return catalog;
}

bool has_id(std::string_view ids, std::string_view id)
{
	for (size_t at = 0; at < ids.size();) {
		const size_t end = std::min(ids.find('\n', at), ids.size());
		if (ids.substr(at, end - at) == id)
			return !id.empty();
		at = end + 1;
	}
	return false;
}

PluginStops judge_stops(std::string_view now, std::string_view before)
{
	PluginStops stops;
	for (size_t at = 0; at < now.size();) {
		const size_t end = std::min(now.find('\n', at), now.size());
		const std::string_view id = now.substr(at, end - at);
		if (!id.empty())
			(has_id(before, id) ? stops.off : stops.once).append(id) += '\n';
		at = end + 1;
	}
	return stops;
}

} // namespace x360
