// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, What's new: what the launcher does in a few lines, and a code for a phone to open the guides on GitHub.
#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

#include "core/navigation.h"
#include "core/release_notes.h"
#include "core/support.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

// Each one's name and its lines.
struct Topic {
	const char *name, *text;
};
constexpr Topic TOPICS[] = {
	{ "news_version", "news_version_text" },
	{ "news_games", "news_games_text" },
	{ "news_server", "news_server_text" },
	{ "news_covers", "news_covers_text" },
	{ "news_files", "news_files_text" },
	{ "news_plugins", "news_plugins_text" },
	{ "news_controllers", "news_controllers_text" },
	{ "news_look", "news_look_text" },
	{ "news_assistants", "news_assistants_text" },
	{ "news_safety", "news_safety_text" },
};

constexpr float HEADING = 38, LINE = 33, GAP = 22;

} // namespace

void Interface::set_release_notes(std::shared_ptr<const std::string> notes)
{
	notes_text_ = std::move(notes);
	list_notes();
}

// The page, once for each language and when GitHub answers: drawing it takes nothing but what's in sight.
void Interface::list_notes()
{
	notes_ = notes_text_ ? release_notes(*notes_text_, texts_.get("language_name")) : std::vector<std::string>();
	news_page_.clear();
	for (const Topic &topic : TOPICS) {
		news_page_.push_back({ texts_.get(topic.name), true });
		const size_t first = news_page_.size();
		if (&topic == TOPICS && !notes_.empty()) {
			for (const std::string &note : notes_)
				news_page_.push_back({ note, false });
			continue;
		}
		const std::string text = texts_.get(topic.text);
		for (size_t at = 0; at < text.size();) {
			const size_t end = std::min(text.find('\n', at), text.size());
			news_page_.push_back({ text.substr(at, end - at), false });
			at = end + 1;
		}
		// What came with this version, without GitHub's.
		if (&topic == TOPICS) {
			for (size_t i = first; i < news_page_.size(); i++)
				notes_.push_back(news_page_[i].text);
		}
	}
}

// Never under someone's thumb: it waits for Home, with nothing open and no button pressed for a moment.
void Interface::watch_news(float seconds)
{
	constexpr float QUIET = 0.8f;
	quiet_ += seconds;
	if (news_waiting_.empty() || tab_ != Home || covered() || !details_.empty() || quiet_ < QUIET)
		return;
	list_notes();
	news_on_all_ = false;
	news_open_ = std::exchange(news_waiting_, {});
}

void Interface::update_release(uint16_t pressed, Request &request)
{
	if (pressed & (BUTTON_LEFT | BUTTON_RIGHT))
		news_on_all_ = !news_on_all_;
	if (!(pressed & (BUTTON_A | BUTTON_B)))
		return;
	settings_.news_seen = std::exchange(news_open_, {});
	request.save_settings = true;
	if (pressed & BUTTON_A && news_on_all_) {
		go_to(Setup);
		section_ = News;
		news_line_ = 0;
		inside_ = true;
	}
}

void Interface::draw_release(Canvas &canvas) const
{
	constexpr float PITCH = 36, WIDE = 760;
	const float list = static_cast<float>(notes_.size()) * PITCH, high = 92 + list + 96;
	const Box box = { 640 - WIDE / 2, 350 - high / 2, WIDE, high };
	canvas.fill({ 0, 0, 1280, 640 }, 0x000000, 0.62f);
	canvas.shadow(box, radius(), 100);
	canvas.fill(box, theme_.surface, 1, radius());
	canvas.text(Font::DisplayExtraBold, 30, box.x + 36, box.y + 48, INK, texts_.get("release_title", { news_open_ }), Align::Left, WIDE - 72);
	for (size_t i = 0; i < notes_.size(); i++) {
		const float y = box.y + 104 + static_cast<float>(i) * PITCH;
		canvas.circle(box.x + 42, y, 3.5f, theme_.accent);
		canvas.text(Font::Text, 20, box.x + 58, y, DIM, notes_[i], Align::Left, WIDE - 94);
	}
	const float y = box.y + high - 82;
	button(canvas, { box.x + 36, y, 336, 54 }, texts_.get("release_good"), !news_on_all_);
	button(canvas, { box.x + 388, y, 336, 54 }, texts_.get("release_all"), news_on_all_);
}

void Interface::update_news(uint16_t pressed)
{
	// It's a page, so it doesn't go round.
	if (pressed & BUTTON_UP && news_line_)
		news_line_--;
	if (pressed & BUTTON_DOWN)
		news_line_++; // as far as there's more, when drawn
	if (pressed & BUTTON_LEFT)
		inside_ = false;
}

// One page that slides, a section at a time, and beside it the code for a phone to open the project.
void Interface::draw_news(Canvas &canvas, float seconds)
{
	static const QrCode CODE = make_qr_code(PROJECT);
	constexpr float SQUARE = 8, TOP = 192, HEIGHT = 428, CODE_TOP = 204; // to the card's edge
	const float side = static_cast<float>(CODE.size + 8) * SQUARE, beside = INSIDE + INSIDE_WIDTH - side, width = beside - 32 - INSIDE;
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 161, INK, texts_.get("news_title"), Align::Left, INSIDE_WIDTH);

	canvas.clip({ INSIDE, TOP, width, HEIGHT });
	float y = TOP - news_scroll_, all = 0;
	std::array<float, std::size(TOPICS)> starts = {};
	size_t topic = 0;
	for (const NewsLine &line : news_page_) {
		if (line.heading) {
			y += topic ? GAP : 0;
			starts[topic++] = y + news_scroll_ - TOP;
		}
		const float high = line.heading ? HEADING : LINE, middle = y + high / 2;
		if (y > TOP - high && y < TOP + HEIGHT) {
			if (line.heading) {
				canvas.text(Font::DisplayBold, 25, INSIDE, middle, INK, line.text, Align::Left, width);
			} else {
				canvas.circle(INSIDE + 4, middle, 3, theme_.accent);
				canvas.text(Font::Text, 20, INSIDE + 18, middle, DIM, line.text, Align::Left, width - 18);
			}
		}
		y += high;
	}
	all = y + GAP + news_scroll_ - TOP;
	canvas.unclip();

	// Past the last one that can be at the top, a press up would seem to do nothing.
	const float last = std::max(0.0f, all - HEIGHT);
	size_t end = 0;
	while (end + 1 < std::size(TOPICS) && starts[end] < last)
		end++;
	news_line_ = std::min(news_line_, end);
	approach(news_scroll_, std::min(starts[news_line_], last), seconds);
	if (last > 0) {
		const Box track = { beside - 20, TOP + 12, 4, HEIGHT - 32 };
		const float part = track.h * HEIGHT / all;
		canvas.fill(track, raised(), 1, 2);
		canvas.fill({ track.x, track.y + (track.h - part) * news_scroll_ / last, track.w, part }, inside_ && !covered() ? theme_.accent : HINT, 1, 2);
	}

	canvas.qr_code(CODE, beside, CODE_TOP, SQUARE, std::min(small_radius(), 8.0f));
	const float middle = beside + side / 2, under = CODE_TOP + side;
	canvas.text(Font::DisplayBold, 21, middle, under + 30, INK, texts_.get("news_more"), Align::Center, side);
	canvas.text(Font::Text, 16, middle, under + 58, DIM, texts_.get("news_scan"), Align::Center, side);
	canvas.text(Font::Text, 16, middle, under + 82, DIM, PROJECT.substr(PROJECT.find("github")), Align::Center, side);
}

} // namespace x360
