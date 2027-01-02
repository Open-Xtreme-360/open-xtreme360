// SPDX-License-Identifier: GPL-3.0-or-later
// What an assistant sees of the settings and changes in them, by the MCP server. It's the same the screens can, and what's
// wrong is refused rather than mended.
#include <algorithm>
#include <cJSON.h>
#include <memory>

#include "services/assistants.h"
#include "ui/interface.h"

namespace x360 {
namespace {

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

constexpr const char *STATES[] = { "trying", "works", "nothing_found", "no_answer" };
// The colors behind the text come from one, so that it can always be read.
constexpr char BACKGROUND[] = "background";

std::string printed(const Json &json)
{
	const std::unique_ptr<char, decltype(&cJSON_free)> line(cJSON_PrintUnformatted(json.get()), cJSON_free);
	return line ? line.get() : "";
}

std::string compact(const std::string &text) { return printed(Json(cJSON_Parse(text.c_str()), cJSON_Delete)); }

// Whether the value is still there once it's read as the file is, which mends what's wrong.
template <typename Read> bool is_kept(const std::string &changed, const Read &read) { return !changed.empty() && compact(read(changed)) == changed; }

} // namespace

std::string Interface::told() const
{
	const Json json(cJSON_CreateObject(), cJSON_Delete);
	cJSON *const settings = cJSON_Parse(write_settings(settings_).c_str());
	for (const char *const name : { "version", "news_seen", "covers", "more_covers", "servers", "plugins_on", "kids_pin", "bad_sectors" })
		cJSON_DeleteItemFromObjectCaseSensitive(settings, name);
	cJSON_AddItemToObject(json.get(), "settings", settings);
	cJSON *const theme = cJSON_Parse(write_theme(theme_).c_str());
	for (const char *const name : { "version", "background_top", "background_bottom" })
		cJSON_DeleteItemFromObjectCaseSensitive(theme, name);
	if (cJSON *const surface = cJSON_DetachItemFromObjectCaseSensitive(theme, "surface"))
		cJSON_AddItemToObject(theme, BACKGROUND, surface);
	cJSON_AddItemToObject(json.get(), "theme", theme);
	cJSON *const themes = cJSON_AddArrayToObject(json.get(), "themes");
	for (const ThemeFile &one : themes_)
		cJSON_AddItemToArray(themes, cJSON_CreateString(one.theme.name.c_str()));
	cJSON *const languages = cJSON_AddArrayToObject(json.get(), "languages");
	for (const LanguageFile &one : languages_)
		cJSON_AddItemToArray(languages, cJSON_CreateString(one.code.c_str()));
	const auto add = [&](cJSON *list, const std::string &url, CoversState state) {
		cJSON *const one = cJSON_CreateObject();
		cJSON_AddStringToObject(one, "address", shown_url(url).c_str());
		cJSON_AddStringToObject(one, "state", STATES[static_cast<size_t>(state)]);
		cJSON_AddItemToArray(list, one);
		return one;
	};
	cJSON *const servers = cJSON_AddArrayToObject(json.get(), "servers");
	for (const std::string &url : settings_.servers) {
		const GameServer *const server = server_at(url);
		cJSON *const one = add(servers, url, server ? state_of(server->state) : CoversState::Trying);
		if (server && server->index)
			cJSON_AddNumberToObject(one, "games", static_cast<double>(server->index->games.size()));
	}
	cJSON *const covers = cJSON_AddArrayToObject(json.get(), "covers");
	for (const std::string &url : settings_.covers)
		add(covers, url, covers_state(url));
	cJSON *const plugins = cJSON_AddArrayToObject(json.get(), "plugins");
	for (const PluginRow &row : plugins_) {
		cJSON *const one = cJSON_CreateObject();
		cJSON_AddStringToObject(one, "id", row.plugin.id.c_str());
		cJSON_AddStringToObject(one, "name", row.plugin.name(language()).c_str());
		cJSON_AddStringToObject(one, "version", row.plugin.version.c_str());
		cJSON_AddBoolToObject(one, "installed", row.installed);
		cJSON_AddBoolToObject(one, "on", row.installed && is_on(row.plugin));
		if (!row.update.empty())
			cJSON_AddStringToObject(one, "update", row.update.c_str());
		cJSON_AddItemToArray(plugins, one);
	}
	return printed(json);
}

std::optional<Request> Interface::change(std::string_view name, const std::string &value)
{
	Request request;
	constexpr std::string_view THEME = "theme.";
	if (name.starts_with(THEME)) {
		name.remove_prefix(THEME.size());
		const bool background = name == BACKGROUND;
		if (picker_ || name == "version" || name == "name" || name == "surface" || name.starts_with("background_"))
			return std::nullopt;
		const std::string changed = with_value(compact(write_theme(look_before_ ? *look_before_ : theme_)), background ? "surface" : name, value);
		if (!is_kept(changed, [](const std::string &text) { return write_theme(parse_theme(text)); }))
			return std::nullopt;
		Theme theme = parse_theme(changed);
		if (background)
			set_background(theme, theme.surface);
		look_before_.reset(); // what was only being shown
		theme_ = theme;
		request.save_theme = true;
		return request;
	}
	// Without these two it would be left outside, and the addresses have their own ways in.
	for (const char *const other : { "ftp", "assistants", "version", "news_seen", "covers", "kids", "kids_pin", "save_backup", "bad_sectors" }) {
		if (name == other)
			return std::nullopt;
	}
	Settings settings = settings_;
	if (name == "time_zone" && settings.time_zone == Settings::CONSOLES_ZONE)
		settings.time_zone = 0; // as the file has none then
	if (name == "time_zone" && value == "null") {
		settings.time_zone = Settings::CONSOLES_ZONE;
	} else {
		const std::string changed = with_value(compact(write_settings(settings)), name, value);
		if (!is_kept(changed, [](const std::string &text) { return write_settings(parse_settings(text)); }))
			return std::nullopt;
		settings = parse_settings(changed);
	}
	if (settings.language != settings_.language) {
		const auto chosen = std::find_if(languages_.begin(), languages_.end(), [&](const LanguageFile &one) { return one.code == settings.language; });
		if (chosen == languages_.end())
			return std::nullopt;
		language_line_ = static_cast<size_t>(chosen - languages_.begin());
		choose_language(language_line_);
	}
	// What isn't looked for can't be installed.
	if (name == "check_updates" && !settings.check_updates)
		settings.auto_update = false;
	else if (name == "auto_update" && settings.auto_update)
		settings.check_updates = true;
	settings_ = settings;
	arrange_all();
	home_selected_ = std::min(home_selected_, home_tiles().size() - 1);
	cards_placed_ = false;
	request.save_settings = true;
	return request;
}

std::optional<Request> Interface::change_theme(const std::string &text)
{
	const Json json(cJSON_Parse(text.c_str()), cJSON_Delete);
	if (!cJSON_IsObject(json.get()) || picker_)
		return std::nullopt;
	const cJSON *const background = cJSON_GetObjectItemCaseSensitive(json.get(), BACKGROUND);
	if (cJSON_IsString(background))
		cJSON_AddStringToObject(json.get(), "surface", background->valuestring);
	Theme theme = parse_theme(printed(json));
	if (background)
		set_background(theme, theme.surface);
	look_before_.reset();
	theme_ = readable(theme);
	Request request;
	request.save_theme = true;
	return request;
}

std::optional<Request> Interface::change_address(bool server, bool add, const std::string &address)
{
	std::vector<std::string> &all = server ? settings_.servers : settings_.covers;
	const auto there = std::find_if(all.begin(), all.end(), [&, url = server ? server_url(address) : covers_url(address)](const std::string &one) { return shown_url(one) == address || (!url.empty() && shown_url(one) == shown_url(url)); });
	Request request;
	if (add) {
		const std::string url = server ? server_url(address) : covers_url(address);
		Settings with = settings_;
		(server ? with.servers : with.covers).push_back(url);
		// Reading them leaves out the ones there's no room for.
		if (url.empty() || there != all.end() || std::find(all.begin(), all.end(), url) != all.end() || parse_settings(write_settings(with)) != with)
			return std::nullopt;
		settings_ = with;
	} else {
		if (there == all.end())
			return std::nullopt;
		all.erase(there);
	}
	sheet_.open = false; // it may have the addresses there were
	request.save_settings = true;
	(server ? request.look_at_servers : request.look_for_covers) = true;
	return request;
}

std::optional<Request> Interface::change_plugin(std::string_view action, const std::string &id)
{
	const auto row = std::find_if(plugins_.begin(), plugins_.end(), [&](const PluginRow &one) { return one.plugin.id == id; });
	if (row == plugins_.end())
		return std::nullopt;
	Request request;
	const bool on = row->installed && is_on(row->plugin);
	if (action == "INSTALL" && (!row->installed || !row->update.empty())) {
		request.install_plugin = id;
	} else if (action == "REMOVE" && row->installed) {
		request.remove_plugin = id;
	} else if (action == "OPEN" && on && !row->plugin.program.empty() && (!progress_ || progress_->finished) && !downloading()) {
		request.open_plugin = id;
	} else if ((action == "ON" && row->installed && !on) || (action == "OFF" && on)) {
		std::erase(settings_.plugins_on, id);
		if (!on)
			settings_.plugins_on.push_back(id);
		list_plugin_apps();
		request.save_settings = true;
	} else {
		return std::nullopt;
	}
	sheet_.open = false;
	return request;
}

} // namespace x360
