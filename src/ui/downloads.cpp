// SPDX-License-Identifier: GPL-3.0-or-later
// The Downloads tab: what's coming, then each of the user's servers with its games.
#include <algorithm>

#include "core/navigation.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr float TOP = 166, ROW = 62, GAP = 8;
constexpr size_t SHOWN = 6;
constexpr std::string_view ICON_DOWNLOAD = "M12 3V15M7 10.5L12 15.5L17 10.5M4 20H20";

} // namespace

void Interface::set_servers(std::vector<GameServer> servers)
{
	servers_ = std::move(servers);
	list_downloads();
}

void Interface::set_downloads(std::vector<Download> downloads)
{
	if (downloads == downloads_)
		return;
	for (const Download &download : downloads) {
		const auto before = std::find_if(downloads_.begin(), downloads_.end(), [&](const Download &one) { return one.game.id == download.game.id; });
		if (download.state == Download::Done && before != downloads_.end() && before->state != Download::Done)
			say("download_done", { download.game.name });
	}
	downloads_ = std::move(downloads);
	list_downloads();
}

const Download *Interface::download_of(const std::string &id) const
{
	const auto found = std::find_if(downloads_.begin(), downloads_.end(), [&](const Download &one) { return one.game.id == id; });
	return found == downloads_.end() ? nullptr : &*found;
}

// Each game once: among those that are coming, or with its server.
void Interface::list_downloads()
{
	const auto key = [this](const DownloadRow &row) { return row.game ? row.game->id : servers_[row.server].url; };
	const std::string selected = download_ < download_rows_.size() ? download_key_ : "";
	download_rows_.clear();
	for (const Download &download : downloads_) {
		if (download.state != Download::Done)
			download_rows_.push_back({ 0, &download.game });
	}
	for (size_t i = 0; i < servers_.size(); i++) {
		download_rows_.push_back({ i, nullptr });
		for (const ServerGame &game : servers_[i].index.games) {
			const Download *const download = download_of(game.id);
			if (!download || download->state == Download::Done)
				download_rows_.push_back({ i, &game });
		}
	}
	const auto same = std::find_if(download_rows_.begin(), download_rows_.end(), [&](const DownloadRow &row) { return key(row) == selected; });
	if (same != download_rows_.end())
		download_ = static_cast<size_t>(same - download_rows_.begin());
	download_ = std::min(download_, download_rows_.empty() ? 0 : download_rows_.size() - 1);
	download_key_ = download_rows_.empty() ? "" : key(download_rows_[download_]);
}

void Interface::add_server()
{
	ask_address(texts_.get("server_add"), [this](Request &request, const std::string &address) {
		if (std::find(settings_.servers.begin(), settings_.servers.end(), address) == settings_.servers.end())
			settings_.servers.push_back(address);
		request.save_settings = request.look_at_servers = true;
	});
}

void Interface::update_downloads(uint16_t pressed, Request &request)
{
	if (pressed & BUTTON_B)
		return go_to(Home);
	if (pressed & BUTTON_X)
		return add_server();
	if (download_rows_.empty())
		return;
	if (pressed & BUTTON_UP && download_ > 0)
		download_--;
	if (pressed & BUTTON_DOWN && download_ + 1 < download_rows_.size())
		download_++;
	const DownloadRow row = download_rows_[download_];
	download_key_ = row.game ? row.game->id : servers_[row.server].url;
	if (!(pressed & BUTTON_A))
		return;
	Sheet sheet;
	if (!row.game) {
		const std::string url = servers_[row.server].url;
		sheet.title = shown_url(url);
		sheet.items.push_back({ texts_.get("server_look"), false, [](Request &r) { r.look_at_servers = true; } });
		sheet.items.push_back({ texts_.get("server_remove"), true, [this, url](Request &r) {
			std::erase(settings_.servers, url);
			r.save_settings = r.look_at_servers = true;
		} });
		return open_sheet(std::move(sheet));
	}
	const std::string id = row.game->id;
	const Download *const download = download_of(id);
	if (!download || download->state == Download::Done) {
		request.download = { servers_[row.server].url, *row.game };
		return say("download_added", { row.game->name });
	}
	sheet.title = row.game->name;
	if (download->state == Download::Paused || download->state == Download::Failed || download->state == Download::Retrying)
		sheet.items.push_back({ texts_.get("download_resume"), false, [id](Request &r) { r.resume_download = id; } });
	if (download->state != Download::Paused && download->state != Download::Failed)
		sheet.items.push_back({ texts_.get("download_pause"), false, [id](Request &r) { r.pause_download = id; } });
	sheet.items.push_back({ texts_.get("download_cancel"), true, [id](Request &r) { r.remove_download = id; } });
	open_sheet(std::move(sheet));
}

std::string Interface::download_text(const Download &download) const
{
	static constexpr const char *ERRORS[] = { "download_wait", "download_network", "download_space", "download_exists", "download_damaged", "download_storage", "download_server" };
	switch (download.state) {
	case Download::Waiting: return texts_.get("download_wait");
	case Download::Running: return download.speed ? texts_.get("download_speed", { bytes_text(download.speed) }) : texts_.get("download_starting");
	case Download::Retrying: return texts_.get("download_retry", { std::to_string(std::max(1, download.retry_in)) });
	case Download::Paused: return texts_.get("download_paused");
	case Download::Failed: return texts_.get(ERRORS[download.error]);
	case Download::Done: return texts_.get("download_here");
	}
	return {};
}

void Interface::draw_downloads(Canvas &canvas, float seconds)
{
	const bool none = settings_.servers.empty() && download_rows_.empty();
	canvas.text(Font::Text, 20, LEFT, 132, DIM, texts_.get(none ? "servers_none" : "servers_note"), Align::Left, WIDTH);
	if (none) {
		canvas.path_outline(ICON_DOWNLOAD, { 640 - 60, 270, 5, 5 }, TAB_DIM, 3);
		canvas.text(Font::Text, 20, 640, 440, DIM, texts_.get("servers_how"), Align::Center, WIDTH);
		return;
	}
	const float last = std::max(0.0f, static_cast<float>(download_rows_.size()) - static_cast<float>(SHOWN));
	approach(download_scroll_, std::clamp(static_cast<float>(download_) - 2, 0.0f, last), seconds, 0.004f);
	const float height = static_cast<float>(SHOWN) * (ROW + GAP);
	// With room for the ring around the first and the last.
	canvas.clip({ LEFT - 16, TOP - 12, WIDTH + 32, height + 14 });
	const auto first = static_cast<size_t>(std::max(0.0f, download_scroll_));
	for (size_t i = first; i < std::min(download_rows_.size(), first + SHOWN + 1); i++) {
		const DownloadRow &row = download_rows_[i];
		const Box box = { LEFT, TOP + (static_cast<float>(i) - download_scroll_) * (ROW + GAP), WIDTH, ROW };
		const float middle = box.y + ROW / 2, right = box.x + WIDTH - 24;
		if (!row.game) {
			static constexpr const char *STATES[] = { "server_looking", "server_games", "server_unreachable", "server_refused", "server_wrong" };
			const GameServer &server = servers_[row.server];
			const std::string name = server.index.name.empty() ? shown_url(server.url) : server.index.name;
			const float width = canvas.text(Font::DisplayBold, 22, box.x + 4, middle + 6, INK, name, Align::Left, 480);
			if (!server.index.name.empty())
				canvas.text(Font::Text, 16, box.x + 20 + width, middle + 8, TAB_DIM, shown_url(server.url), Align::Left, 360);
			canvas.text(Font::Text, 18, right, middle + 6, server.state <= GameServer::Ready ? DIM : STAR,
				texts_.get(STATES[server.state], { std::to_string(server.index.games.size()) }), Align::Right, 380);
			continue;
		}
		const Download *const download = download_of(row.game->id);
		const bool coming = download && download->state != Download::Done;
		canvas.fill(box, theme_.surface, 1, radius());
		const float width = canvas.text(Font::TextSemiBold, 20, box.x + 24, middle, INK, row.game->name, Align::Left, coming ? 420 : 640);
		canvas.text(Font::Text, 16, box.x + 40 + width, middle + 1, TAB_DIM,
			row.game->system + (row.game->system.empty() || !row.game->bytes ? "" : ", ") + (row.game->bytes ? bytes_text(row.game->bytes) : ""), Align::Left, 220);
		if (coming) {
			const float share = download->total ? static_cast<float>(static_cast<double>(download->done) / static_cast<double>(download->total)) : 0;
			canvas.text(Font::TextSemiBold, 18, right, middle, INK, std::to_string(static_cast<int>(share * 100)) + "%", Align::Right);
			meter(canvas, { right - 220, middle - 4, 150, 8 }, share, download->state == Download::Running ? theme_.accent : TAB_DIM);
			canvas.text(Font::Text, 17, right - 240, middle, download->state == Download::Failed ? STAR : DIM, download_text(*download), Align::Right, 300);
		} else {
			canvas.text(Font::TextSemiBold, 18, right, middle, download ? theme_.accent : INK, texts_.get(download ? "download_here" : "download_get"), Align::Right);
		}
	}
	if (!download_rows_.empty())
		focus(canvas, { LEFT, TOP + (static_cast<float>(download_) - download_scroll_) * (ROW + GAP), WIDTH, ROW }, radius());
	canvas.unclip();
}

} // namespace x360
