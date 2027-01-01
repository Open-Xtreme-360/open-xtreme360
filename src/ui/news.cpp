// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, What's new: what the launcher does in a few lines, and a code for a phone to open the whole guide on GitHub.
#include <algorithm>
#include <iterator>
#include <utility>

#include "core/navigation.h"
#include "core/release_notes.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

// Each one's name, its lines, and its guide in the language that's on.
struct Topic {
	const char *name, *text, *link;
};
constexpr Topic TOPICS[] = {
	{ "news_version", "news_version_text", "news_version_link" },
	{ "news_games", "news_games_text", "news_games_link" },
	{ "news_server", "news_server_text", "news_server_link" },
	{ "news_covers", "news_covers_text", "news_covers_link" },
	{ "news_files", "news_files_text", "news_files_link" },
	{ "news_plugins", "news_plugins_text", "news_plugins_link" },
	{ "news_controllers", "news_controllers_text", "news_controllers_link" },
	{ "news_look", "news_look_text", "news_look_link" },
	{ "news_assistants", "news_assistants_text", "news_assistants_link" },
	{ "news_safety", "news_safety_text", "news_safety_link" },
};

} // namespace

void Interface::set_release_notes(std::shared_ptr<const std::string> notes)
{
	notes_text_ = std::move(notes);
	list_notes();
}

// GitHub's, or what came with this version.
void Interface::list_notes()
{
	notes_ = notes_text_ ? release_notes(*notes_text_, texts_.get("language_name")) : std::vector<std::string>();
	if (!notes_.empty())
		return;
	const std::string own = texts_.get(TOPICS[0].text);
	for (size_t at = 0; at < own.size();) {
		const size_t end = std::min(own.find('\n', at), own.size());
		notes_.push_back(own.substr(at, end - at));
		at = end + 1;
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
	news_line_ = move_along(news_line_, std::size(TOPICS), pressed);
	if (pressed & BUTTON_LEFT)
		inside_ = false;
}

void Interface::draw_news(Canvas &canvas)
{
	constexpr float FIRST = 192, PITCH = 40.5f, LIST = 250, TEXT = INSIDE + LIST + 32, TEXT_WIDTH = INSIDE + INSIDE_WIDTH - TEXT;
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 161, INK, texts_.get("news_title"), Align::Left, INSIDE_WIDTH);
	for (size_t i = 0; i < std::size(TOPICS); i++) {
		const Box row = { INSIDE, FIRST + static_cast<float>(i) * PITCH, LIST, 36 };
		const bool here = news_line_ == i, lit = here && inside_ && !covered();
		if (here)
			canvas.fill(row, lit ? theme_.accent : raised(), 1, small_radius());
		canvas.text(Font::TextSemiBold, 18, row.x + 14, row.y + row.h / 2, lit ? text_color_on(theme_.accent) : INK, texts_.get(TOPICS[i].name), Align::Left, LIST - 28);
	}

	const Topic &topic = TOPICS[news_line_];
	canvas.text(Font::DisplayBold, 25, TEXT, 212, INK, texts_.get(topic.name), Align::Left, TEXT_WIDTH);
	// A line each, always: it's to be read at a glance.
	float y = 252;
	const auto item = [&](std::string_view text) {
		canvas.circle(TEXT + 4, y, 3, theme_.accent);
		canvas.text(Font::Text, 18, TEXT + 18, y, DIM, text, Align::Left, TEXT_WIDTH - 18);
		y += 32;
	};
	if (news_line_ == 0) {
		for (const std::string &note : notes_)
			item(note);
	} else {
		const std::string text = texts_.get(topic.text);
		for (size_t at = 0; at < text.size();) {
			const size_t end = std::min(text.find('\n', at), text.size());
			item(std::string_view(text).substr(at, end - at));
			at = end + 1;
		}
	}

	const std::string link = texts_.get(topic.link);
	if (link != news_link_) {
		news_link_ = link;
		news_code_ = make_qr_code(link);
	}
	if (!news_code_.size)
		return;
	constexpr float SQUARE = 4;
	const float side = static_cast<float>(news_code_.size + 8) * SQUARE;
	canvas.qr_code(news_code_, TEXT, 596 - side, SQUARE, std::min(small_radius(), 8.0f));
	const float beside = TEXT + side + 22, width = TEXT + TEXT_WIDTH - beside;
	canvas.text(Font::TextSemiBold, 18, beside, 452, INK, texts_.get("news_more"), Align::Left, width);
	const int lines = canvas.paragraph(Font::Text, 16, beside, 480, DIM, texts_.get("news_scan"), width, 2);
	// For who would rather type it: the site, the project and the page, a line each.
	constexpr std::string_view SITE = "https://github.com/", PAGE = "/blob/main/";
	std::string_view rest = link;
	if (!rest.starts_with(SITE))
		return;
	rest.remove_prefix(8);
	const size_t project = rest.find('/', rest.find('/') + 1), page = rest.find(PAGE);
	float line = 480 + static_cast<float>(lines) * 21.6f + 8;
	for (const std::string_view part : { rest.substr(0, project), project == rest.npos ? std::string_view() : rest.substr(project + 1, page == rest.npos ? page : page - project - 1), page == rest.npos ? std::string_view() : rest.substr(page + PAGE.size()) }) {
		if (!part.empty())
			canvas.text(Font::Text, 15, beside, line, DIM, part, Align::Left, width);
		line += 20;
	}
}

} // namespace x360
