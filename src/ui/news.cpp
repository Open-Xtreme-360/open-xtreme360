// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, What's new: what the launcher does in a few lines, and a code for a phone to open the whole guide on GitHub.
#include <algorithm>
#include <iterator>

#include "core/navigation.h"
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
	const std::string text = texts_.get(topic.text);
	float y = 250;
	for (std::string_view left = text; !left.empty();) {
		const size_t end = std::min(left.find('\n'), left.size());
		canvas.circle(TEXT + 4, y, 3, theme_.accent);
		y += static_cast<float>(canvas.paragraph(Font::Text, 18, TEXT + 18, y, DIM, left.substr(0, end), TEXT_WIDTH - 18, 2)) * 24.3f + 8;
		left.remove_prefix(std::min(end + 1, left.size()));
	}

	const std::string link = texts_.get(topic.link);
	if (link != news_link_) {
		news_link_ = link;
		news_code_ = make_qr_code(link);
	}
	if (!news_code_.size)
		return;
	// Dark on light with a light border, as phones want them, and each square a whole number of pixels at 720p and at 1080p.
	constexpr float SQUARE = 4;
	const float side = static_cast<float>(news_code_.size + 8) * SQUARE;
	const Box paper = { TEXT, 596 - side, side, side };
	canvas.fill(paper, 0xFFFFFF, 1, std::min(small_radius(), 8.0f));
	for (int row = 0; row < news_code_.size; row++) {
		for (int x = 0; x < news_code_.size; x++) {
			const int from = x;
			while (x < news_code_.size && news_code_.dark(x, row))
				x++;
			if (x > from)
				canvas.fill({ paper.x + static_cast<float>(from + 4) * SQUARE, paper.y + static_cast<float>(row + 4) * SQUARE, static_cast<float>(x - from) * SQUARE, SQUARE }, 0x000000);
		}
	}
	const float beside = paper.x + paper.w + 22, width = TEXT + TEXT_WIDTH - beside;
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
