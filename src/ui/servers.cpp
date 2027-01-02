// SPDX-License-Identifier: GPL-3.0-or-later
// What the Games tab has from the user's servers: the games that aren't here yet, among the others, and the bar that looks
// for one in both. The servers themselves are in Settings, General.
#include <algorithm>
#include <cmath>

#include "core/navigation.h"
#include "core/text.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr uint16_t NO_SERVER = 0xFFFF; // of a download whose server isn't there now
constexpr float OFF_AFTER = 60; // seconds
constexpr char HIDDEN[] = "••••••••";

float share_of(const Download &download)
{
	return download.total ? static_cast<float>(static_cast<double>(download.done) / static_cast<double>(download.total)) : 0;
}

} // namespace

void Interface::set_servers(std::vector<GameServer> servers, std::shared_ptr<const Shelf> shelf)
{
	servers_ = std::move(servers);
	if (shelf != shelf_) {
		const std::string selected = selected_path();
		shelf_.swap(shelf);
		list_coming();
		arrange(games_, selected);
	}
}

bool Interface::downloading() const { return std::any_of(downloads_.begin(), downloads_.end(), is_active); }

bool Interface::held_by_downloads(const std::string &title)
{
	if (!downloading())
		return false;
	ask(title, texts_.get("downloads_hold"), texts_.get("downloads_pause_all"), [](Request &request) { request.pause_downloads = true; });
	return true;
}

// Turns the console off a while after the downloads are over, unless someone is there to say no.
void Interface::follow_off(float seconds)
{
	if (off_in_ <= 0)
		return;
	if (downloading()) {
		if (std::exchange(off_asked_, false))
			dialog_.reset();
		off_in_ = 0;
		return;
	}
	if ((progress_ && !progress_->finished) || update_.state == UpdateStatus::Downloading)
		return;
	const auto text = [&] { return texts_.get("downloads_off_in", { std::to_string(static_cast<int>(std::ceil(off_in_))) }); };
	if (!std::exchange(off_asked_, true)) {
		ask(texts_.get("menu_off"), text(), texts_.get("menu_off"), [](Request &request) { request.power = Power::Off; });
	} else if (!dialog_) {
		off_asked_ = off_when_done_ = false;
		off_in_ = 0;
		return;
	}
	const float before = std::ceil(off_in_);
	off_in_ -= seconds;
	if (off_in_ <= 0) {
		dialog_.reset();
		off_asked_ = off_when_done_ = false;
		off_due_ = true;
	} else if (std::ceil(off_in_) != before) {
		dialog_->text = text();
	}
}

void Interface::set_downloads(std::vector<Download> downloads)
{
	if (downloads == downloads_)
		return;
	bool same = downloads.size() == downloads_.size(), ended = false;
	for (size_t i = 0; i < downloads.size(); i++) {
		const Download &download = downloads[i], *const before = download_of(download.game.id);
		if (download.state == Download::Done && before && before->state != Download::Done) {
			say("download_done", { download.game.name });
			// Only if they're still there for it.
			if (download.game.id == to_play_id_) {
				to_play_id_.clear();
				if (tab_ == Games && !covered())
					to_play_ = download.game.path;
			}
		}
		ended = ended || (before && is_active(*before) && (download.state == Download::Done || download.state == Download::Failed));
		same = same && before == &downloads_[i] && (before->state == Download::Done) == (download.state == Download::Done);
	}
	const std::string selected = same ? "" : selected_path();
	downloads_ = std::move(downloads);
	// By themselves: not because someone paused or removed the last one.
	if (off_when_done_ && ended && !downloading())
		off_in_ = OFF_AFTER;
	// The bytes that come don't move a game.
	if (!same) {
		list_coming();
		arrange(games_, selected);
	}
}

const Download *Interface::download_of(std::string_view id) const
{
	const auto found = std::find_if(downloads_.begin(), downloads_.end(), [&](const Download &one) { return one.game.id == id; });
	return found == downloads_.end() ? nullptr : &*found;
}

const Download *Interface::coming(const Game &game) const
{
	const Download *const download = game.server ? download_of(server_id(game)) : nullptr;
	return download && download->state != Download::Done ? download : nullptr;
}

// What comes shows smoothly, though it's told of a few times a second.
void Interface::follow_downloads(float seconds)
{
	constexpr float LASTS = 2.2f;
	sheen_ = still ? 0 : std::fmod(sheen_ + seconds / LASTS, 1.0f);
	for (auto &[id, share] : filled_) {
		if (const Download *const download = download_of(id))
			share += (share_of(*download) - share) * (1 - std::exp(-5 * seconds));
	}
}

float Interface::filled(const Game &game) const
{
	const auto at = filled_.find(server_id(game));
	return at == filled_.end() ? 0 : std::clamp(at->second, 0.0f, 1.0f);
}

// Where the colors end, with a light that goes down to it while more comes.
void Interface::draw_edge(Canvas &canvas, const Box &box, float share, bool going) const
{
	const float y = box.y + box.h * share, near = std::min(y - box.y, box.y + box.h - y), corner = radius();
	// Inside the rounded corners.
	const float in = near < corner ? corner - std::sqrt(std::max(0.0f, corner * corner - (corner - near) * (corner - near))) : 0;
	if (going && y > box.y + corner) {
		constexpr float TALL = 26;
		canvas.clip({ box.x, box.y + corner, box.w, y - box.y - corner });
		for (int i = 0; i < 4; i++) {
			const float part = TALL / 4 * static_cast<float>(i + 1);
			canvas.fill({ box.x + in, box.y + corner + (y - box.y - corner + TALL) * sheen_ - part, box.w - 2 * in, part }, 0xFFFFFF, 0.05f);
			canvas.fill({ box.x + in, y - part, box.w - 2 * in, part }, theme_.accent, 0.07f);
		}
		canvas.unclip();
	}
	canvas.fill({ box.x + in, y - 1, box.w - 2 * in, 2 }, going ? theme_.accent : TAB_DIM);
}

void Interface::list_coming()
{
	coming_.clear();
	std::erase_if(filled_, [this](const auto &one) {
		const Download *const download = download_of(one.first);
		return !download || download->state == Download::Done;
	});
	for (const Download &download : downloads_) {
		if (download.state != Download::Done)
			filled_.try_emplace(download.game.id, share_of(download));
	}
	for (const Download &download : downloads_) {
		if (download.state == Download::Done)
			continue;
		const std::optional<uint32_t> at = shelf_->find(download.game.id);
		// As the server has it now, which may tell more than when it was asked for.
		coming_.push_back(at ? shelf_->games[*at] : game_to_come(download.game, NO_SERVER));
	}
}

GamesShown Interface::games_shown() const { return settings_.servers.empty() && coming_.empty() ? GamesShown::All : settings_.games_shown; }

// The library's, which are in order, and the servers', which are too: thousands, so they're put together by where each of
// the few goes among them.
void Interface::list_games()
{
	const GamesShown show = games_shown();
	const GameOrder before(settings_.sort, settings_.reversed, settings_.favorites_first);
	const std::string query = fold_text(looking_for_);
	struct Few {
		const Game *game;
		std::string name;
	};
	std::vector<Few> few;
	const auto add = [&](const std::vector<Game> &games) {
		for (const Game &game : games) {
			std::string name = fold_text(game.name);
			if (query.empty() || has_words(name, query))
				few.push_back({ &game, std::move(name) });
		}
	};
	if (show == GamesShown::All || show == GamesShown::Here)
		add(games_.games);
	if (show != GamesShown::Here)
		add(coming_);
	std::sort(few.begin(), few.end(), [&](const Few &a, const Few &b) { return before(*a.game, a.name, *b.game, b.name); });

	std::vector<uint32_t> many;
	if (show == GamesShown::All || show == GamesShown::Servers) {
		std::vector<bool> hidden = find_on_shelf(*shelf_, games_.games);
		for (const Game &game : coming_) {
			if (const auto at = shelf_->find(server_id(game)))
				hidden[*at] = true;
		}
		many = pick_from_shelf(*shelf_, hidden, looking_for_, settings_.sort, settings_.reversed);
	}
	std::vector<const Game *> &shown = games_.shown;
	shown.clear();
	shown.reserve(few.size() + many.size());
	auto from = many.begin();
	const auto add_until = [&](std::vector<uint32_t>::iterator to) {
		for (; from != to; ++from)
			shown.push_back(&shelf_->games[*from]);
	};
	for (const Few &one : few) {
		add_until(std::partition_point(from, many.end(), [&](uint32_t at) { return before(shelf_->games[at], shelf_->word(at), *one.game, one.name); }));
		shown.push_back(one.game);
	}
	add_until(many.end());
}

// What was to be played once it came, now that it's in the library.
const Game *Interface::came_to_play()
{
	const std::string path = std::exchange(to_play_, "");
	// The others go on, and it's here for later.
	if (downloading())
		return nullptr;
	const auto found = std::find_if(games_.games.begin(), games_.games.end(), [&](const Game &game) {
		const size_t drive = game.path.find(":/");
		return drive != std::string::npos && fold_text(game.path.substr(drive + 2)) == fold_text(path);
	});
	if (found != games_.games.end())
		return &*found;
	say("plugin_needed");
	return nullptr;
}

// Brings a game that isn't here, or says what can be done while it comes.
void Interface::bring(const Game &game, Request &request)
{
	const std::string_view id = server_id(game);
	const Download *const download = coming(game);
	if (!download) {
		const std::optional<uint32_t> at = shelf_->find(id);
		if (!at)
			return;
		request.download = { shelf_->url(*at), shelf_->source(*at) };
		return say("download_added", { game.name });
	}
	Sheet sheet;
	sheet.title = game.name;
	add_download_items(sheet, *download);
	open_sheet(std::move(sheet));
}

void Interface::add_download_items(Sheet &sheet, const Download &download) const
{
	const std::string id = download.game.id;
	if (download.state == Download::Paused || download.state == Download::Failed || download.state == Download::Retrying)
		sheet.items.push_back({ texts_.get("download_resume"), false, [id](Request &r) { r.resume_download = id; } });
	if (download.state != Download::Paused && download.state != Download::Failed)
		sheet.items.push_back({ texts_.get("download_pause"), false, [id](Request &r) { r.pause_download = id; } });
	sheet.items.push_back({ texts_.get("download_cancel"), true, [id](Request &r) { r.remove_download = id; } });
}

void Interface::open_offer(const Game &game)
{
	Sheet sheet;
	sheet.title = game.name;
	sheet.face = game;
	sheet.facts = kind_text(game) + (game.size_bytes ? ", " + bytes_text(game.size_bytes) : "");
	const Download *const download = coming(game);
	const std::optional<uint32_t> at = shelf_->find(server_id(game));
	const bool rom = game.kind == GameKind::Rom, there = at && shelf_->streams(*at);
	sheet.note = download ? download_text(*download) : texts_.get(there ? "offer_note_there" : "offer_note", { server_name(game) });
	if (download)
		add_download_items(sheet, *download);
	// Another console's games come in a moment, so they're played as soon as they do.
	if (!download && rom)
		sheet.items.push_back({ texts_.get("action_play"), false, [this, path = game.path](Request &r) {
			if (const Game *const one = shown_game(path)) {
				to_play_id_ = server_id(*one);
				bring(*one, r);
			}
		} });
	if (!download && there)
		sheet.items.push_back({ texts_.get("offer_play_there"), false, [this, id = std::string(server_id(game))](Request &r) {
			if (const auto one = shelf_->find(id); one && shelf_->streams(*one) && !held_by_downloads(shelf_->games[*one].name)) {
				r.play_there = { shelf_->url(*one), shelf_->source(*one) };
				say("network_preparing", { shelf_->games[*one].name });
			}
		} });
	if (!download)
		sheet.items.push_back({ texts_.get("download_get"), false, [this, path = game.path](Request &r) {
			if (const Game *const one = shown_game(path))
				bring(*one, r);
		} });
	open_sheet(std::move(sheet));
}

std::string Interface::veiled(std::string text) const { return settings_.hide_private && !text.empty() ? HIDDEN : text; }

std::string Interface::server_name(const Game &game) const
{
	if (!game.server || game.server > shelf_->servers.size())
		return "";
	const Shelf::Place &place = shelf_->servers[game.server - 1u];
	return veiled(place.index->name.empty() ? shown_url(place.url) : place.index->name);
}

// With a tenth while it's low, where it matters.
std::string Interface::speed_text(uint64_t speed) const
{
	constexpr uint64_t MB = 1'000'000;
	const uint64_t tenths = speed / (MB / 10);
	return texts_.get("download_speed", { speed < MB || speed >= 10 * MB ? bytes_text(speed) : std::to_string(tenths / 10) + texts_.get("decimal_point") + std::to_string(tenths % 10) + " MB" });
}

std::string Interface::download_text(const Download &download) const
{
	static constexpr const char *ERRORS[] = { "download_wait", "download_network", "download_space", "download_exists", "download_damaged", "download_storage", "download_server" };
	switch (download.state) {
	case Download::Waiting:
		return texts_.get(saves_.state == SaveBackupStatus::Copying || saves_.state == SaveBackupStatus::Restoring ? "download_saves_first" : "download_wait");
	case Download::Running: return download.speed ? speed_text(download.speed) : texts_.get("download_starting");
	case Download::Retrying: return texts_.get("download_retry", { std::to_string(std::max(1, download.retry_in)) });
	case Download::Paused: return texts_.get("download_paused");
	case Download::Failed: return texts_.get(ERRORS[download.error]);
	case Download::Done: return texts_.get("download_here");
	}
	return {};
}

// Over the cover of a game that isn't here: that it can be brought, or how much of it came.
void Interface::draw_offer(Canvas &canvas, const Box &box, const Game &game, bool to_the_end) const
{
	const Download *const download = coming(game);
	if (!download) {
		const float x = box.x + box.w - 24, y = box.y + 24;
		canvas.circle(x, y, 15, DARK, 0.78f);
		return canvas.path_outline(ICON_DOWNLOAD, { x - 9, y - 9, 0.75f, 0.75f }, INK, 2);
	}
	constexpr float HEIGHT = 36;
	const Box strip = { box.x, box.y + box.h - HEIGHT, box.w, HEIGHT };
	canvas.fill(strip, DARK, 0.82f, to_the_end ? std::min(radius(), HEIGHT / 2) : 0, ImDrawFlags_RoundCornersBottom);
	// Alone on a narrow cover, and always so for a speed, whose width changes.
	constexpr uint32_t LONG_SPEED = 888'000'000;
	const std::string part = std::to_string(static_cast<int>(share_of(*download) * 100)) + "%", text = download_text(*download);
	const bool running = download->state == Download::Running, failed = download->state == Download::Failed;
	const float room = strip.w - 72, middle = strip.y + HEIGHT / 2;
	if (Canvas::text_width(Font::Text, NOTE, running ? speed_text(LONG_SPEED) : text) > room) {
		canvas.text(Font::DisplayBold, NOTE, strip.x + strip.w / 2, middle, failed ? STAR : INK, part, Align::Center);
		return;
	}
	canvas.text(Font::DisplayBold, NOTE, strip.x + 12, middle, INK, part);
	canvas.text(Font::Text, NOTE, strip.x + strip.w - 12, middle, failed ? STAR : DIM, text, Align::Right, room);
}

void Interface::ask_search()
{
	in_bar_ = true;
	name_ = NameEntry{ texts_.get("games_search"), looking_for_, {}, {}, {}, false, {}, true };
}

void Interface::look_for(const std::string &text)
{
	looking_for_ = text;
	games_.selected = 0;
	arrange(games_, "");
	games_.scroll = 0;
}

// Over the games, and it goes away with them as they go up.
void Interface::draw_search_bar(Canvas &canvas, const Box &box, float end) const
{
	const bool typing = name_ && name_->live;
	canvas.fill(box, theme_.surface, 1, radius());
	// A thin line rather than the cards' light.
	if (typing || in_bar_ || games_.shown.empty())
		canvas.outline(box, theme_.accent, radius(), 1.5f, 0.6f);
	const float middle = box.y + box.h / 2;
	canvas.ring(box.x + 26, middle - 2, 7, DIM, 2.2f);
	canvas.line({ { box.x + 31, middle + 3 }, { box.x + 37, middle + 9 } }, DIM, 2.4f);
	const std::string count = texts_.get(games_.shown.size() == 1 ? "games_count_one" : "games_count", { std::to_string(games_.shown.size()) });
	const float counted = canvas.text(Font::Text, NOTE, box.x + box.w - 18, middle, DIM, count, Align::Right);
	const float typed = canvas.text(Font::Text, BODY, box.x + 50, middle, looking_for_.empty() ? TAB_DIM : INK, looking_for_.empty() && !typing ? texts_.get("games_search") : looking_for_,
		Align::Left, box.w - 84 - counted);
	if (typing) {
		canvas.fill({ box.x + 53 + (looking_for_.empty() ? 0 : typed), middle - 13, 2, 26 }, theme_.accent);
		return;
	}
	// What opens the keyboard, and what's wrong with a server.
	const float label = canvas.text(Font::Text, NOTE, end, middle, DIM, texts_.get("games_keyboard"), Align::Right);
	const Box key = { end - label - 48, middle - 13, 38, 26 };
	canvas.outline(key, EDGE, 8, 2);
	canvas.text(Font::TextSemiBold, CAP, key.x + key.w / 2, middle, INK, "LS", Align::Center);
	static constexpr const char *STATES[] = { "server_looking", "server_games", "server_unreachable", "server_refused", "server_wrong" };
	const auto worst = std::max_element(servers_.begin(), servers_.end(), [](const GameServer &a, const GameServer &b) { return rank(a.state) < rank(b.state); });
	if (worst != servers_.end() && worst->state != GameServer::Ready)
		canvas.text(Font::Text, NOTE, key.x - 20, middle, worst->state == GameServer::Looking ? DIM : STAR, texts_.get(STATES[worst->state]), Align::Right, key.x - box.x - box.w - 40);
}

int Interface::rank(GameServer::State state) { return state == GameServer::Ready ? 0 : state == GameServer::Looking ? 1 : 2; }

CoversState Interface::state_of(GameServer::State state)
{
	return state == GameServer::Looking ? CoversState::Trying : state == GameServer::Ready ? CoversState::Works : state == GameServer::Unreachable ? CoversState::Silent : CoversState::Empty;
}

const GameServer *Interface::server_at(const std::string &url) const
{
	const auto found = std::find_if(servers_.begin(), servers_.end(), [&](const GameServer &one) { return one.url == url; });
	return found == servers_.end() ? nullptr : &*found;
}

void Interface::add_server()
{
	ask_address(texts_.get("server_add"), [this](Request &request, const std::string &address) {
		if (std::find(settings_.servers.begin(), settings_.servers.end(), address) == settings_.servers.end())
			settings_.servers.push_back(address);
		request.save_settings = request.look_at_servers = true;
		choose_servers(settings_.servers.size() - 1);
		say("server_added");
	}, "", texts_.get("server_own"));
}

void Interface::choose_servers(size_t selected)
{
	if (settings_.servers.empty())
		return add_server();
	Sheet sheet;
	sheet.title = texts_.get("option_servers");
	if (settings_.servers.size() < 4) // with room for it
		sheet.note = texts_.get("note_server");
	for (const std::string &url : settings_.servers) {
		sheet.items.push_back({ veiled(shown_url(url)), false, [this, url](Request &) {
			Sheet one;
			one.title = veiled(shown_url(url));
			one.items.push_back({ texts_.get("server_look"), false, [this](Request &r) { r.look_at_servers = true; choose_servers(); } });
			one.items.push_back({ texts_.get("server_remove"), true, [this, url](Request &r) {
				std::erase(settings_.servers, url);
				r.save_settings = r.look_at_servers = true;
			} });
			open_sheet(std::move(one));
		}, {}, url });
	}
	sheet.items.push_back({ texts_.get("covers_another"), false, [this](Request &) { add_server(); } });
	sheet.items.push_back({ texts_.get("server_look"), false, [this](Request &r) { r.look_at_servers = true; choose_servers(settings_.servers.size() + 1); } });
	sheet.selected = selected;
	open_sheet(std::move(sheet));
}

} // namespace x360
