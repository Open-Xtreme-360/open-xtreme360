// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, Look: the launcher's own themes and the user's, each shown on all of the screen as it's gone through.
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
constexpr float GAP = 20, WIDTH = (INSIDE_WIDTH - 2 * GAP) / COLUMNS, HEIGHT = 66, STEP = 108;

Box theme_place(size_t i, float top) { return { INSIDE + static_cast<float>(i % COLUMNS) * (WIDTH + GAP), top + static_cast<float>(i / COLUMNS) * STEP, WIDTH, HEIGHT }; }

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

// Whether there's one that looks like it, whatever its name.
bool Interface::has_look(const Theme &theme) const
{
	return std::any_of(themes_.begin(), themes_.end(), [&](const ThemeFile &one) { return same_look(one.theme, theme); });
}

// The look there was, if it's the user's own and in no file yet, gets one while there's room.
void Interface::choose_theme(size_t at, Request &request)
{
	if (!has_look(theme_) && themes_.size() < THEMES_MAX) {
		const std::string name = texts_.get("themes_mine");
		const auto taken = [&](const std::string &wanted) { return std::any_of(themes_.begin(), themes_.end(), [&](const ThemeFile &one) { return one.theme.name == wanted; }); };
		Theme before = theme_;
		before.name = name;
		for (int i = 2; taken(before.name); i++)
			before.name = name + " " + std::to_string(i);
		request.keep_theme = { before, before.name };
	}
	request.save_theme = theme_ != themes_[at].theme;
	theme_ = themes_[at].theme;
}

// Asks for its name.
void Interface::save_look()
{
	if (themes_.size() >= THEMES_MAX)
		return say("themes_full");
	ask_name(texts_.get("look_save"), "", [this](Request &r, const std::string &name) {
		if (const auto keeping = keep_theme(name))
			r = *keeping;
		else
			say("themes_taken");
	});
}

// False when the press goes out of them, by the top or the bottom.
bool Interface::update_themes(uint16_t pressed, Request &request)
{
	const size_t count = std::min(themes_.size() + 1, THEMES_MAX);
	size_t at = theme_at_;
	if (pressed & BUTTON_LEFT) {
		if (at % COLUMNS == 0) {
			inside_ = false;
			return true;
		}
		at--;
	} else if (pressed & BUTTON_RIGHT) {
		at = (at + 1) % count;
	} else if (pressed & BUTTON_DOWN) {
		if (at / COLUMNS == (count - 1) / COLUMNS)
			return false;
		at = std::min(at + COLUMNS, count - 1); // the last row may be short
	} else if (pressed & BUTTON_UP) {
		if (at < COLUMNS)
			return false;
		at -= COLUMNS;
	}
	if (at != theme_at_) {
		undo_look();
		theme_at_ = at;
		if (at < themes_.size()) {
			look_before_ = theme_;
			theme_ = themes_[at].theme;
		}
		return true;
	}
	if (pressed & BUTTON_A && at == themes_.size()) {
		save_look();
	} else if (pressed & BUTTON_A) {
		undo_look();
		if (has_look(theme_) || themes_.size() < THEMES_MAX)
			choose_theme(at, request);
		else
			ask(themes_[at].theme.name, texts_.get("themes_lose"), texts_.get("action_choose"), [this, name = themes_[at].theme.name](Request &r) {
				if (const auto chosen = std::find_if(themes_.begin(), themes_.end(), [&](const ThemeFile &one) { return one.theme.name == name; }); chosen != themes_.end())
					choose_theme(static_cast<size_t>(chosen - themes_.begin()), r);
			});
	} else if (pressed & BUTTON_Y && at < themes_.size() && !themes_[at].file.empty()) {
		ask(themes_[at].theme.name, texts_.get("themes_remove"), texts_.get("action_delete"), [file = themes_[at].file](Request &r) { r.remove_theme = file; });
	}
	return true;
}

// Gives where they end.
float Interface::draw_themes(Canvas &canvas, float top) const
{
	const size_t count = std::min(themes_.size() + 1, THEMES_MAX);
	for (size_t i = 0; i < count; i++) {
		const Box box = theme_place(i, top);
		const float name_y = box.y + box.h + 18;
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
		canvas.fill({ box.x + 12, box.y + 10, 90, 46 }, one.surface, 1, corner);
		canvas.fill({ box.x + 22, box.y + 36, 50, 11 }, one.accent, 1, std::min(corner, 5.5f));
		canvas.fill({ box.x + 120, box.y + 16, 88, 8 }, INK, 0.85f, std::min(corner, 4.0f));
		canvas.fill({ box.x + 120, box.y + 33, 60, 8 }, INK, 0.4f, std::min(corner, 4.0f));
		canvas.text(Font::Text, 18, box.x, name_y, INK, one.name, Align::Left, box.w);
		if (one == (look_before_ ? *look_before_ : theme_))
			outline_look(canvas, box, small_radius(), EDGE);
	}
	return top + static_cast<float>((count - 1) / COLUMNS + 1) * STEP;
}

Box Interface::theme_box(float top) const { return theme_place(theme_at_, top); }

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
	request.keep_theme = { theme_, file };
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
	undo_look();
	Request request;
	choose_theme(static_cast<size_t>(found - themes_.begin()), request);
	return request;
}

} // namespace x360
