// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, What's new: what the launcher does in a few lines, and a code for a phone to open the guides on GitHub.
#include <algorithm>
#include <utility>

#include "core/navigation.h"
#include "core/release_notes.h"
#include "core/support.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
void Interface::set_release_notes(std::shared_ptr<const std::string> notes)
{
	notes_text_ = std::move(notes);
	list_notes();
}

// What came with this version: as GitHub tells it, once it answers, or as the launcher knows it.
void Interface::list_notes()
{
	notes_ = notes_text_ ? release_notes(*notes_text_, texts_.get("language_name")) : std::vector<std::string>();
	if (!notes_.empty())
		return;
	const std::string text = texts_.get("news_version_text");
	for (size_t at = 0; at < text.size();) {
		const size_t end = std::min(text.find('\n', at), text.size());
		notes_.push_back(text.substr(at, end - at));
		at = end + 1;
	}
}

// Never under someone's thumb: it waits for Home, with nothing open and no button pressed for a moment.
void Interface::watch_news(float seconds)
{
	constexpr float QUIET = 0.8f;
	quiet_ += seconds;
	if (news_waiting_.empty() || settings_.kids || tab_ != Home || covered() || !details_.empty() || quiet_ < QUIET)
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
	canvas.text(Font::DisplayExtraBold, TITLE, box.x + 36, box.y + 48, INK, texts_.get("release_title", { news_open_ }), Align::Left, WIDE - 72);
	for (size_t i = 0; i < notes_.size(); i++) {
		const float y = box.y + 104 + static_cast<float>(i) * PITCH;
		canvas.circle(box.x + 42, y, 3.5f, theme_.accent);
		canvas.text(Font::Text, BODY, box.x + 58, y, DIM, notes_[i], Align::Left, WIDE - 94);
	}
	const float y = box.y + high - 82;
	button(canvas, { box.x + 36, y, 336, 54 }, texts_.get("release_good"), !news_on_all_);
	button(canvas, { box.x + 388, y, 336, 54 }, texts_.get("release_all"), news_on_all_);
}

// What came with this version, and beside it the code for a phone to open the project's guides.
void Interface::draw_news(Canvas &canvas) const
{
	static const QrCode CODE = make_qr_code(PROJECT);
	constexpr float SQUARE = 8, CODE_TOP = 142, BOTTOM = 604, LINE = 27, GAP = 11;
	const float side = static_cast<float>(CODE.size + 8) * SQUARE, beside = INSIDE + INSIDE_WIDTH - side, width = beside - 32 - INSIDE;
	canvas.text(Font::DisplayExtraBold, TITLE, INSIDE, 161, INK, texts_.get("news_version"), Align::Left, width);
	float y = 210;
	for (const std::string &note : notes_) {
		if (y + LINE > BOTTOM)
			break;
		canvas.circle(INSIDE + 4, y, 3, theme_.accent);
		y += LINE * static_cast<float>(canvas.paragraph(Font::Text, BODY, INSIDE + 18, y, INK, note, width - 18, 2)) + GAP;
	}
	canvas.qr_code(CODE, beside, CODE_TOP, SQUARE, std::min(small_radius(), 8.0f));
	const float middle = beside + side / 2, under = CODE_TOP + side;
	canvas.text(Font::DisplayBold, HEAD, middle, under + 30, INK, texts_.get("news_more"), Align::Center, side);
	canvas.text(Font::Text, NOTE, middle, under + 60, DIM, texts_.get("news_scan"), Align::Center, side);
	canvas.text(Font::Text, NOTE, middle, under + 86, DIM, PROJECT.substr(PROJECT.find("github")), Align::Center, side);
}

} // namespace x360
