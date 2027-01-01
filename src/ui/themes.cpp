// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, Themes: the launcher's own and the user's, each shown on all of the screen as it's gone through.
#include <algorithm>
#include <cstddef>
#include <iterator>

#include "core/files.h"
#include "core/navigation.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr size_t COLUMNS = 3;

} // namespace

void Interface::set_themes(std::vector<ThemeFile> users)
{
	const std::string name = theme_at_ < themes_.size() ? themes_[theme_at_].theme.name : "";
	themes_ = own_themes();
	// Files there's no room for stay where they are.
	std::move(users.begin(), users.begin() + static_cast<std::ptrdiff_t>(std::min(users.size(), THEMES_MAX - themes_.size())), std::back_inserter(themes_));
	const auto same = std::find_if(themes_.begin(), themes_.end(), [&](const ThemeFile &one) { return one.theme.name == name; });
	theme_at_ = same == themes_.end() ? 0 : static_cast<size_t>(same - themes_.begin());
}

// On the one there is.
void Interface::enter_themes()
{
	const auto same = std::find_if(themes_.begin(), themes_.end(), [&](const ThemeFile &one) { return one.theme == theme_; });
	theme_at_ = same == themes_.end() ? 0 : static_cast<size_t>(same - themes_.begin());
}

void Interface::update_themes(uint16_t pressed, Request &request)
{
	const size_t count = std::min(themes_.size() + 1, THEMES_MAX);
	size_t at = theme_at_;
	if (pressed & BUTTON_LEFT) {
		if (at % COLUMNS == 0) {
			inside_ = false;
			return;
		}
		at--;
	} else if (pressed & BUTTON_RIGHT) {
		at = (at + 1) % count;
	} else if (pressed & BUTTON_DOWN) {
		// The last row may be short.
		at = at + COLUMNS < count ? at + COLUMNS : at / COLUMNS < (count - 1) / COLUMNS ? count - 1 : at % COLUMNS;
	} else if (pressed & BUTTON_UP) {
		at = at >= COLUMNS ? at - COLUMNS : std::min((count - 1) / COLUMNS * COLUMNS + at, count - 1);
	}
	if (at != theme_at_) {
		undo_look();
		theme_at_ = at;
		if (at < themes_.size()) {
			look_before_ = theme_;
			theme_ = themes_[at].theme;
		}
		return;
	}
	if (pressed & BUTTON_A && at == themes_.size()) {
		ask_name(texts_.get("themes_save"), "", [this](Request &r, const std::string &name) {
			if (const auto keeping = keep_theme(name))
				r = *keeping;
			else
				say("themes_taken");
		});
	} else if (pressed & BUTTON_A) {
		undo_look();
		request.save_theme = theme_ != themes_[at].theme;
		theme_ = themes_[at].theme;
	} else if (pressed & BUTTON_Y && at < themes_.size() && !themes_[at].file.empty()) {
		ask(themes_[at].theme.name, texts_.get("themes_remove"), texts_.get("action_delete"), [file = themes_[at].file](Request &r) { r.remove_theme = file; });
	}
}

void Interface::draw_themes(Canvas &canvas, float seconds)
{
	// A part of the next row shows, as there's more below.
	constexpr float GAP = 20, WIDTH = (INSIDE_WIDTH - 2 * GAP) / COLUMNS, HEIGHT = 84, STEP = 132, TOP = 190;
	constexpr Box VIEW = { INSIDE - 8, TOP - 10, INSIDE_WIDTH + 16, 438 };
	const bool focused = inside_ && !covered();
	const Theme &kept = look_before_ ? *look_before_ : theme_;
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 150, INK, texts_.get("settings_themes"));
	canvas.text(Font::Text, 17, INSIDE + INSIDE_WIDTH, 152, DIM, texts_.get(themes_.size() < THEMES_MAX ? "themes_note" : "themes_full"), Align::Right);
	const size_t count = std::min(themes_.size() + 1, THEMES_MAX);
	// By whole rows.
	constexpr float SEEN = 3 * STEP;
	const float all = static_cast<float>((count - 1) / COLUMNS + 1) * STEP, last = std::max(0.0f, all - SEEN);
	approach(themes_scroll_, std::clamp(static_cast<float>(theme_at_ / COLUMNS) * STEP - STEP, 0.0f, last), seconds);
	const auto place = [&](size_t i) { return Box{ INSIDE + static_cast<float>(i % COLUMNS) * (WIDTH + GAP), TOP + static_cast<float>(i / COLUMNS) * STEP - themes_scroll_, WIDTH, HEIGHT }; };
	const auto outline = [&](const Box &box, uint32_t color) {
		canvas.outline(box.grown(3), theme_.surface, outer(small_radius(), 3), 3);
		canvas.outline(box.grown(4.3f), color, outer(small_radius(), 4.3f), 1.4f, 0.8f);
	};
	canvas.clip(VIEW);
	for (size_t i = 0; i < count; i++) {
		const Box box = place(i);
		if (box.y + STEP < VIEW.y || box.y > VIEW.y + VIEW.h)
			continue;
		const float name_y = box.y + box.h + 20;
		if (i == themes_.size()) {
			canvas.fill(box, raised(), 1, small_radius());
			canvas.path_outline(ICON_PEN, { box.x + box.w / 2 - 12, box.y + box.h / 2 - 12, 1, 1 }, INK, 2);
			canvas.text(Font::Text, 18, box.x, name_y, INK, texts_.get("themes_save"), Align::Left, box.w);
			continue;
		}
		const Theme &one = themes_[i].theme;
		// A small screen of it.
		const float corner = static_cast<float>(one.corner_radius) * 0.5f;
		canvas.gradient(box, one.background_top, one.background_bottom, small_radius());
		canvas.outline(box, INK, small_radius(), 1, 0.12f);
		canvas.fill({ box.x + 14, box.y + 14, 96, 56 }, one.surface, 1, corner);
		canvas.fill({ box.x + 24, box.y + 48, 52, 12 }, one.accent, 1, std::min(corner, 6.0f));
		canvas.fill({ box.x + 128, box.y + 20, 84, 8 }, INK, 0.85f, std::min(corner, 4.0f));
		canvas.fill({ box.x + 128, box.y + 38, 58, 8 }, INK, 0.4f, std::min(corner, 4.0f));
		canvas.text(Font::Text, 18, box.x, name_y, INK, one.name, Align::Left, box.w);
		if (one == kept)
			outline(box, EDGE);
	}
	const Box &now = line_ring(place(theme_at_));
	if (focused)
		outline(now, theme_.accent);
	canvas.unclip();
	if (last > 0) {
		const Box track = { INSIDE + INSIDE_WIDTH + 14, TOP, 4, VIEW.h - 26 };
		const float part = track.h * SEEN / all;
		canvas.fill({ track.x, track.y + (track.h - part) * themes_scroll_ / last, track.w, part }, focused ? theme_.accent : HINT, 1, 2);
	}
}

// From an assistant, or saving one's own.
std::optional<Request> Interface::keep_theme(const std::string &name)
{
	constexpr size_t BYTES_MAX = 36; // for the .json to fit too
	std::string file = name.substr(0, BYTES_MAX);
	while (name.size() > BYTES_MAX && !file.empty() && (static_cast<unsigned char>(file.back()) & 0x80))
		file.pop_back(); // rather than half of a character
	while (file.ends_with(' ') || file.ends_with('.'))
		file.pop_back();
	const bool taken = std::any_of(own_themes().begin(), own_themes().end(), [&](const ThemeFile &one) { return one.theme.name == name; });
	const bool mine = std::any_of(themes_.begin(), themes_.end(), [&](const ThemeFile &one) { return one.theme.name == name; });
	if (taken || (!mine && themes_.size() == THEMES_MAX) || !is_file_name(file))
		return std::nullopt;
	undo_look();
	theme_.name = name;
	Request request;
	request.save_theme = true;
	request.save_theme_as = file;
	return request;
}

std::optional<Request> Interface::remove_theme(std::string_view name)
{
	const auto found = std::find_if(themes_.begin(), themes_.end(), [&](const ThemeFile &one) { return !one.file.empty() && one.theme.name == name; });
	if (found == themes_.end())
		return std::nullopt;
	Request request;
	request.remove_theme = found->file;
	return request;
}

std::optional<Request> Interface::use_theme(std::string_view name)
{
	const auto found = std::find_if(themes_.begin(), themes_.end(), [&](const ThemeFile &one) { return one.theme.name == name; });
	if (picker_ || found == themes_.end())
		return std::nullopt;
	look_before_.reset();
	theme_ = found->theme;
	Request request;
	request.save_theme = true;
	return request;
}

} // namespace x360
