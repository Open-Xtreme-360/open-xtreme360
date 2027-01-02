// SPDX-License-Identifier: GPL-3.0-or-later
// The downloads up close: what's coming, how fast, and what waits. It rises from the corner that tells of them.
#include "ui/interface.h"

#include <algorithm>
#include <array>
#include <span>

#include "core/navigation.h"
#include "core/shelf.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr float TOP = 94, BOTTOM = 644; // between the tabs and the hints

} // namespace

// The one that runs, or the first that could.
const Download *Interface::main_download() const
{
	const Download *best = nullptr;
	constexpr int RANK[] = { 2, 0, 1, 3, 4, 5 }; // by state
	for (const Download &one : downloads_) {
		if (one.state != Download::Done && (!best || RANK[one.state] < RANK[best->state]))
			best = &one;
	}
	return best;
}

void Interface::follow_speed(float seconds)
{
	const Download *const main = main_download();
	if (!main)
		speeds_.clear();
	else
		speeds_.follow(main->done, main->state == Download::Running ? main->speed : 0, seconds);
}

void Interface::update_transfers(uint16_t pressed, Request &request)
{
	if (pressed & (BUTTON_B | BUTTON_RIGHT_THUMB)) {
		transfers_open_ = false;
		return;
	}
	if (coming_.empty())
		return;
	transfer_ = move_along(std::min(transfer_, coming_.size()), coming_.size() + 1, pressed);
	if (transfer_ == coming_.size()) {
		if (pressed & BUTTON_A)
			off_when_done_ = !off_when_done_;
		return;
	}
	const Download *const chosen = coming(coming_[transfer_]);
	if (!chosen)
		return;
	const std::string id = chosen->game.id;
	if (pressed & BUTTON_A)
		(chosen->state == Download::Paused || chosen->state == Download::Failed || chosen->state == Download::Retrying ? request.resume_download : request.pause_download) = id;
	else if (pressed & BUTTON_X)
		ask(chosen->game.name, texts_.get("download_cancel_note"), texts_.get("download_cancel_yes"), [id](Request &r) { r.remove_download = id; }, texts_.get("download_keep"));
}

std::string Interface::left_text(const Download &download) const
{
	const uint32_t speed = speeds_.average();
	if (download.state != Download::Running || !speed || download.total <= download.done)
		return "–";
	const uint64_t minutes = (download.total - download.done) / speed / 60;
	return minutes < 1 ? texts_.get("time_under_minute")
		: !(minutes % 60) ? texts_.get("time_hours_only", { std::to_string(minutes / 60) })
		: minutes < 60 ? texts_.get("time_minutes", { std::to_string(minutes) })
					   : texts_.get("time_hours", { std::to_string(minutes / 60), std::to_string(minutes % 60) });
}

void Interface::draw_speeds(Canvas &canvas, const Box &box, float seconds)
{
	canvas.fill(box, theme_.surface, 1, radius());
	constexpr float PAD = 18, WORDS = 84;
	const Box graph = { box.x + PAD, box.y + PAD, box.w - 2 * PAD - WORDS, box.h - 2 * PAD };
	// Room over the highest, which it goes to little by little.
	const float highest = std::max(static_cast<float>(speeds_.highest()) * 1.15f, 100'000.0f);
	if (speed_scale_ <= 0)
		speed_scale_ = highest;
	approach(speed_scale_, highest, seconds / 3, highest * 0.002f);
	for (int i = 0; i < 3; i++) {
		const float part = static_cast<float>(i) / 2, y = graph.y + graph.h * part;
		canvas.fill({ graph.x, y - 0.5f, graph.w, 1 }, EDGE, 0.25f);
		if (i < 2)
			canvas.text(Font::Text, NOTE, box.x + box.w - PAD, y, DIM, speed_text(static_cast<uint64_t>(speed_scale_ * (1 - part))), Align::Right, WORDS - 8);
	}
	// One line that slides as the seconds go by. The two newest are still past the edge, as each is drawn with a part of those
	// beside it: so nothing in sight ever jumps.
	const float step = graph.w / static_cast<float>(SpeedHistory::SECONDS - 3);
	std::array<ImVec2, SpeedHistory::SECONDS> points;
	const size_t count = speeds_.size();
	for (size_t i = 0; i < count; i++) {
		const auto at = [&](size_t ago) { return static_cast<float>(speeds_.ago(std::min(ago, count - 1))); };
		const float speed = (at(i ? i - 1 : 0) + 2 * at(i) + at(i + 1)) / 4;
		points[i] = { graph.x + graph.w - step * (static_cast<float>(i) + speeds_.part() - 2), graph.y + graph.h * (1 - std::min(speed / speed_scale_, 1.0f)) };
	}
	canvas.clip({ graph.x, graph.y - 2, graph.w, graph.h + 3 });
	canvas.area(std::span(points.data(), count), graph.y + graph.h, speeds_.still() ? DIM : theme_.accent, 2.5f);
	canvas.unclip();
}

void Interface::draw_transfers(Canvas &canvas, float seconds)
{
	if (transfers_shown_ <= 0)
		return;
	const float top = BOTTOM - (BOTTOM - TOP) * transfers_shown_;
	canvas.clip({ 0, top, 1280, BOTTOM - top });
	canvas.fill({ 0, top, 1280, BOTTOM - top }, theme_.background_bottom);
	const Download *const main = main_download();
	const auto game = std::find_if(coming_.begin(), coming_.end(), [&](const Game &one) { return main && server_id(one) == main->game.id; });
	if (game == coming_.end()) {
		canvas.text(Font::DisplayBold, TITLE, 640, top + 250, INK, texts_.get("downloads_over"), Align::Center);
		canvas.unclip();
		return;
	}
	constexpr float WORDS = LEFT + 174;
	const Box face = { LEFT, top + 22, 144, 192 };
	canvas.shadow(face, radius(), theme_.shadow);
	cover(canvas, face, *game, radius(), 0, false);
	const float share = filled(*game);
	canvas.text(Font::DisplayExtraBold, TITLE, WORDS, top + 48, INK, main->game.name, Align::Left, RIGHT - WORDS - 130);
	canvas.text(Font::DisplayExtraBold, TITLE, RIGHT, top + 48, INK, std::to_string(static_cast<int>(share * 100)) + "%", Align::Right);
	meter(canvas, { WORDS, top + 84, RIGHT - WORDS, 10 }, share, main->state == Download::Running ? theme_.accent : DIM);
	const auto fact = [&](int column, const char *name, const std::string &value) {
		const float x = WORDS + 244 * static_cast<float>(column);
		canvas.text(Font::Text, NOTE, x, top + 132, DIM, texts_.get(name), Align::Left, 232);
		canvas.text(Font::DisplayBold, HEAD, x, top + 164, INK, value, Align::Left, 232);
	};
	fact(0, "download_now", main->state == Download::Running ? speed_text(speeds_.now()) : download_text(*main));
	fact(1, "download_peak", speed_text(speeds_.peak()));
	fact(2, "download_left", left_text(*main));
	fact(3, "download_came", texts_.get("download_of", { bytes_text(main->done), bytes_text(main->total ? main->total : main->game.bytes) }));
	draw_speeds(canvas, { LEFT, top + 236, WIDTH, 106 }, seconds);

	constexpr size_t ROWS = 3;
	constexpr float ROW = 44, GAP = 4;
	transfer_ = std::min(transfer_, coming_.size());
	const size_t last = std::min(transfer_, coming_.size() - 1), first = last < ROWS ? 0 : last - ROWS + 1;
	for (size_t i = first; i < std::min(coming_.size(), first + ROWS); i++) {
		const Download *const one = coming(coming_[i]);
		if (!one)
			continue;
		const Box row = { LEFT, top + 356 + (ROW + GAP) * static_cast<float>(i - first), WIDTH, ROW };
		const bool here = i == transfer_;
		const uint32_t ink = here && !dialog_ ? text_color_on(theme_.accent) : INK;
		canvas.fill(row, here && !dialog_ ? theme_.accent : theme_.surface, 1, small_radius());
		const float middle = row.y + ROW / 2;
		canvas.text(Font::TextSemiBold, BODY, row.x + 20, middle, ink, one->game.name, Align::Left, 560);
		canvas.text(Font::Text, NOTE, row.x + row.w - 120, middle, ink, one == main && one->state == Download::Running ? texts_.get("download_short") : download_text(*one), Align::Right, 400);
		canvas.text(Font::Text, NOTE, row.x + row.w - 20, middle, ink, bytes_text(one->total ? one->total : one->game.bytes), Align::Right, 90);
	}
	const Box off = { LEFT, top + 506, WIDTH, ROW };
	const bool lit = transfer_ == coming_.size() && !dialog_;
	canvas.fill(off, lit ? theme_.accent : theme_.surface, 1, small_radius());
	canvas.text(Font::TextSemiBold, BODY, off.x + 20, off.y + ROW / 2, lit ? text_color_on(theme_.accent) : INK, texts_.get("downloads_off"), Align::Left, 800);
	toggle(canvas, { off.x + off.w - 70, off.y + 7, 52, 30 }, off_when_done_, lit, off_knob_);
	canvas.unclip();
}

} // namespace x360
