// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/cover_address.h"

#include <algorithm>

#include "core/cover.h"
#include "core/game_server.h"

namespace x360 {
namespace {

std::string system_name(const Game &game)
{
	constexpr struct {
		std::string_view ours, name;
	} NAMES[] = {
		{ "NES", "Nintendo - Nintendo Entertainment System" },
		{ "SNES", "Nintendo - Super Nintendo Entertainment System" },
		{ "Game Boy", "Nintendo - Game Boy" },
		{ "GBA", "Nintendo - Game Boy Advance" },
		{ "Mega Drive", "Sega - Mega Drive - Genesis" },
		{ "PS1", "Sony - PlayStation" },
	};
	if (game.path.ends_with(".gbc") || game.path.ends_with(".GBC"))
		return "Nintendo - Game Boy Color";
	const auto known = std::find_if(std::begin(NAMES), std::end(NAMES), [&](const auto &one) { return one.ours == game.system; });
	return known == std::end(NAMES) ? game.system : std::string(known->name);
}

// False if it's asked for and there's none.
bool put(std::string &url, std::string_view place, const std::string &value)
{
	for (size_t at = url.find(place); at != std::string::npos; at = url.find(place, at)) {
		if (value.empty())
			return false;
		const std::string text = url_of("", value);
		url.replace(at, place.size(), text);
		at += text.size();
	}
	return true;
}

} // namespace

std::string covers_url(std::string_view typed)
{
	std::string url = server_url(typed.empty() || typed.contains("://") ? std::string(typed) : "https://" + std::string(typed));
	if (url.contains('{') && !typed.ends_with('/'))
		url.pop_back();
	return url;
}

std::vector<std::string> cover_urls(const std::string &address, const Game &game, Art art)
{
	const std::string name = shared_cover_name(game);
	if (address.empty() || name.empty())
		return {};
	if (!address.contains('{')) {
		const std::string file = name + (art == Art::Cover ? "" : "-wide");
		return { url_of(address, file + ".jpg"), url_of(address, file + ".png") };
	}
	const bool rom = game.kind == GameKind::Rom;
	std::string file = rom ? name : "";
	// As those who share them by name write it.
	std::replace(file.begin(), file.end(), '&', '_');
	const std::string system = rom ? system_name(game) : "";
	std::string joined = system;
	std::replace(joined.begin(), joined.end(), ' ', '_');
	std::string url = address;
	if (art != Art::Cover || !put(url, "{id}", rom ? "" : name) || !put(url, "{system}", system) || !put(url, "{system_}", joined) || !put(url, "{name}", file))
		return {};
	return { url };
}

std::string covers_json(const std::vector<std::pair<std::string, CoversState>> &addresses)
{
	constexpr const char *STATES[] = { "trying", "works", "no_covers", "no_answer" };
	std::string json = "[";
	for (const auto &[address, state] : addresses) {
		json += json.size() > 1 ? ",{\"address\":\"" : "{\"address\":\"";
		for (const char c : shown_url(address)) {
			if (c == '"' || c == '\\')
				json += '\\';
			if (static_cast<unsigned char>(c) >= ' ')
				json += c;
		}
		json += std::string("\",\"state\":\"") + STATES[static_cast<size_t>(state)] + "\"}";
	}
	return json + "]";
}

} // namespace x360
