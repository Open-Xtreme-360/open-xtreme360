// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/shelf.h"

#include <algorithm>
#include <numeric>

#include "core/text.h"

namespace x360 {
namespace {

// The consoles' names as the emulators' plug-in gives them, whatever the folder is called.
std::string system_of(const ServerGame &game)
{
	constexpr std::pair<std::string_view, const char *> ENDS[] = { { ".nes", "NES" }, { ".sfc", "SNES" }, { ".smc", "SNES" }, { ".gb", "Game Boy" },
		{ ".gbc", "Game Boy" }, { ".gba", "GBA" }, { ".md", "Mega Drive" }, { ".gen", "Mega Drive" } };
	const std::string path = fold_text(game.path);
	for (const auto &[end, name] : ENDS) {
		if (path.ends_with(end))
			return name;
	}
	return game.system;
}

uint32_t sum_of(std::string_view text)
{
	uint32_t hash = 2166136261;
	for (const char c : text)
		hash = (hash ^ static_cast<uint8_t>(c)) * 16777619;
	return hash;
}

constexpr std::string_view SCHEME = "server:/";

// The console's plug-in asks for the pieces without encryption.
bool can_stream(const Shelf::Place &place, const Game &game, const ServerGame &source)
{
	return place.index->streaming && source.streaming && game.kind == GameKind::Folder && !source.path.empty() && place.url.starts_with("http://");
}

std::vector<std::string_view> words_of(std::string_view query)
{
	std::vector<std::string_view> words;
	for (size_t at = 0; at < query.size();) {
		const size_t end = std::min(query.find(' ', at), query.size());
		if (end > at)
			words.push_back(query.substr(at, end - at));
		at = end + 1;
	}
	return words;
}

} // namespace

bool has_words(std::string_view folded, std::string_view query)
{
	const std::vector<std::string_view> words = words_of(query);
	return std::all_of(words.begin(), words.end(), [&](std::string_view word) { return folded.contains(word); });
}

Game game_to_come(const ServerGame &source, uint16_t server)
{
	Game game;
	const bool original = source.system == "Xbox", mine = original || source.system.empty() || source.system == "Xbox 360";
	game.kind = mine ? original ? GameKind::Classic : GameKind::Folder : GameKind::Rom;
	game.title_id = mine ? source.title_id : 0;
	game.name = mine || source.path.empty() ? source.name : rom_name(source.path.substr(source.path.rfind('/') + 1));
	// Ends as the file does, for its cover to be looked for by the same name.
	const size_t file = source.path.rfind('/');
	game.path = std::string(SCHEME) + source.id + "/" + (file == std::string::npos ? source.name + ".game" : source.path.substr(file + 1));
	game.system = mine ? "" : system_of(source);
	game.size_bytes = source.bytes;
	game.server = server;
	return game;
}

std::string_view server_id(const Game &game)
{
	return game.server ? std::string_view(game.path).substr(SCHEME.size(), game.path.find('/', SCHEME.size()) - SCHEME.size()) : "";
}

std::optional<uint32_t> Shelf::find(std::string_view id) const
{
	const auto at = std::lower_bound(ids.begin(), ids.end(), id, [this](uint32_t one, std::string_view wanted) { return server_id(games[one]) < wanted; });
	return at != ids.end() && server_id(games[*at]) == id ? std::optional(*at) : std::nullopt;
}

bool Shelf::streams(size_t at) const
{
	return can_stream(servers[games[at].server - 1u], games[at], source(at));
}

std::shared_ptr<const Shelf> make_shelf(std::vector<Shelf::Place> servers)
{
	auto shelf = std::make_shared<Shelf>();
	shelf->servers = std::move(servers);
	struct Row {
		Game game;
		std::string word;
		uint32_t source;
		bool streams;
	};
	std::vector<Row> rows;
	size_t all = 0;
	for (const Shelf::Place &place : shelf->servers)
		all += place.index->games.size();
	rows.reserve(all);
	for (size_t server = 0; server < shelf->servers.size(); server++) {
		const std::vector<ServerGame> &games = shelf->servers[server].index->games;
		for (size_t i = 0; i < games.size(); i++) {
			Game game = game_to_come(games[i], static_cast<uint16_t>(server + 1));
			std::string word = fold_text(game.name);
			const bool streams = can_stream(shelf->servers[server], game, games[i]);
			rows.push_back({ std::move(game), std::move(word), static_cast<uint32_t>(i), streams });
		}
	}
	// The same copy in two servers shows once: from the first that lets it be played from there, or from the first.
	std::vector<uint32_t> order(rows.size());
	std::iota(order.begin(), order.end(), 0u);
	std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
		if (rows[a].game.path != rows[b].game.path)
			return rows[a].game.path < rows[b].game.path;
		return rows[a].streams != rows[b].streams ? rows[a].streams : a < b;
	});
	order.erase(std::unique(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return rows[a].game.path == rows[b].game.path; }), order.end());
	std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
		return rows[a].word != rows[b].word ? rows[a].word < rows[b].word : rows[a].game.path < rows[b].game.path;
	});
	const auto count = static_cast<uint32_t>(order.size());
	shelf->games.reserve(count);
	shelf->sources.reserve(count);
	shelf->ids.reserve(count);
	shelf->starts.reserve(count + 1);
	for (const uint32_t at : order) {
		Row &row = rows[at];
		const ServerGame &source = shelf->servers[row.game.server - 1u].index->games[row.source];
		const auto place = static_cast<uint32_t>(shelf->games.size());
		if (!source.path.empty())
			shelf->paths.emplace_back(sum_of(fold_text(source.path)), place);
		else
			shelf->names.emplace_back(sum_of(row.word), place);
		shelf->ids.push_back(place);
		if (row.game.title_id)
			shelf->titles.emplace_back(row.game.title_id, place);
		shelf->starts.push_back(static_cast<uint32_t>(shelf->words.size()));
		shelf->words += row.word + "\n";
		shelf->sources.push_back(row.source);
		shelf->games.push_back(std::move(row.game));
	}
	shelf->starts.push_back(static_cast<uint32_t>(shelf->words.size()));
	for (auto *const list : { &shelf->paths, &shelf->names })
		std::sort(list->begin(), list->end());
	std::sort(shelf->ids.begin(), shelf->ids.end(), [&](uint32_t a, uint32_t b) { return server_id(shelf->games[a]) < server_id(shelf->games[b]); });
	std::sort(shelf->titles.begin(), shelf->titles.end());
	shelf->paths.shrink_to_fit();
	shelf->titles.shrink_to_fit();
	shelf->words.shrink_to_fit();
	// As sort_games has them: what has no size stays last, and ties go by name.
	for (const bool reversed : { false, true }) {
		std::vector<uint32_t> &places = shelf->sizes[reversed];
		places.resize(count);
		std::iota(places.begin(), places.end(), 0u);
		std::stable_sort(places.begin(), places.end(), [&](uint32_t a, uint32_t b) {
			const uint64_t x = shelf->games[a].size_bytes, y = shelf->games[b].size_bytes;
			return !x || !y ? x > y : reversed ? x < y : x > y;
		});
	}
	shelf->names_back.resize(count);
	std::iota(shelf->names_back.rbegin(), shelf->names_back.rend(), 0u);
	return shelf;
}

std::vector<bool> find_on_shelf(const Shelf &shelf, const std::vector<Game> &games)
{
	std::vector<bool> here(shelf.games.size());
	for (const Game &game : games) {
		const auto all_like = [&](const std::vector<std::pair<uint32_t, uint32_t>> &list, const std::string &text, bool path) {
			const uint32_t sum = sum_of(text);
			for (auto at = std::lower_bound(list.begin(), list.end(), std::pair(sum, 0u)); at != list.end() && at->first == sum; ++at) {
				if ((path ? fold_text(shelf.source(at->second).path) : shelf.word(at->second)) == text && (shelf.games[at->second].kind == GameKind::Rom) == (game.kind == GameKind::Rom))
					here[at->second] = true;
			}
		};
		const size_t drive = game.path.find(":/");
		all_like(shelf.paths, fold_text(game.path.substr(drive == std::string::npos ? 0 : drive + 2)), true);
		if (!shelf.names.empty())
			all_like(shelf.names, fold_text(game.name), false);
		// The same game kept in another way. Discs share an ID, so they only go by their path.
		const auto title = std::lower_bound(shelf.titles.begin(), shelf.titles.end(), std::pair(game.title_id, 0u));
		if (game.title_id && title != shelf.titles.end() && title->first == game.title_id && (title + 1 == shelf.titles.end() || title[1].first != game.title_id))
			here[title->second] = true;
	}
	return here;
}

std::vector<uint32_t> pick_from_shelf(const Shelf &shelf, const std::vector<bool> &hidden, std::string_view query, SortOrder order, bool reversed)
{
	const std::string folded = fold_text(query);
	const std::vector<std::string_view> words = words_of(folded);
	const size_t count = shelf.games.size();
	std::vector<uint32_t> picked;
	picked.reserve(count);
	const auto fits = [&](size_t at) {
		const std::string_view word = shelf.word(at);
		return !hidden[at] && std::all_of(words.begin(), words.end(), [&](std::string_view one) { return word.contains(one); });
	};
	// Never played, they go by name when it's that order.
	const std::vector<uint32_t> *const places = order == SortOrder::Size ? &shelf.sizes[reversed] : order == SortOrder::Name && reversed ? &shelf.names_back : nullptr;
	for (size_t i = 0; i < count; i++) {
		const uint32_t at = places ? (*places)[i] : static_cast<uint32_t>(i);
		if (fits(at))
			picked.push_back(at);
	}
	return picked;
}

} // namespace x360
