// SPDX-License-Identifier: GPL-3.0-or-later
// In Files, where a game is to go: the other drives on the left, and on the right how the chosen one would be with it.
#include <algorithm>

#include "core/navigation.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {

void Interface::open_moving(const Game &game)
{
	if (progress_ && !progress_->finished)
		return say("files_busy");
	moving_from_ = tab_;
	const std::string path = game.path;
	go_to(Files);
	moving_ = path;
	move_to_ = 0;
	cards_placed_ = false;
}

// Where the library looks for games, other than where it is.
std::vector<const Drive *> Interface::moving_targets() const
{
	std::vector<const Drive *> targets;
	for (const Drive &drive : drives_) {
		if (drive.kind != Drive::Internal && drive.kind != Drive::System && !drive.unreadable && !moving_.starts_with(drive.root))
			targets.push_back(&drive);
	}
	return targets;
}

void Interface::update_moving(uint16_t pressed, Request &request)
{
	const Game *const game = find(moving_);
	if (pressed & BUTTON_B || !game) {
		const std::string path = std::exchange(moving_, "");
		cards_placed_ = false;
		if (moving_from_ != Files)
			go_to(moving_from_);
		if (game)
			details_ = path;
		return;
	}
	const std::vector<const Drive *> targets = moving_targets();
	move_to_ = move_along(std::min(move_to_, targets.empty() ? 0 : targets.size() - 1), targets.size(), pressed);
	if (!(pressed & BUTTON_A) || targets.empty())
		return;
	const Drive &drive = *targets[move_to_];
	if (game->size_bytes > drive.free_bytes)
		return say("move_full");
	// Each copy is read back, as the other one is deleted.
	request.job = FileJob{ FileAction::Move, items_to_drive(*game, drive.root), true };
	moving_.clear();
	cards_placed_ = false;
}

void Interface::draw_moving(Canvas &canvas, float seconds)
{
	(void)seconds;
	constexpr float TOP = 116, HEIGHT = 504, PLACES = 300, LIST = 384, CARD = 118, GAP = 18;
	const Game *const game = find(moving_);
	if (!game)
		return;
	const std::vector<const Drive *> targets = moving_targets();
	if (targets.empty()) {
		canvas.text(Font::DisplayBold, TITLE, 640, 330, INK, texts_.get("move_none"), Align::Center);
		canvas.text(Font::Text, BODY, 640, 376, DIM, texts_.get("move_none_note"), Align::Center);
		return;
	}
	move_to_ = std::min(move_to_, targets.size() - 1);
	const auto bar = [&](const Box &box, const Drive &drive, int64_t change) {
		const auto total = static_cast<float>(std::max<uint64_t>(drive.total_bytes, 1));
		const float used = 1 - static_cast<float>(drive.free_bytes) / total, then = std::clamp(used + static_cast<float>(change) / total, 0.0f, 1.0f);
		canvas.fill(box, raised(), 1, box.h / 2);
		canvas.fill({ box.x, box.y, std::max(box.h, box.w * std::max(used, then)), box.h }, theme_.accent, change ? 0.4f : 1, box.h / 2);
		canvas.fill({ box.x, box.y, std::max(box.h, box.w * std::min(used, then)), box.h }, theme_.accent, 1, box.h / 2);
	};
	choose_card(cards_, move_to_, !std::exchange(cards_placed_, true));
	cards_.each(0, targets.size(), [&](size_t i) {
		const Box box = { LEFT, TOP + static_cast<float>(i) * (CARD + GAP), PLACES, CARD };
		begin_surface(canvas, box, cards_.of(i), 16);
		canvas.text(Font::DisplayBold, HEAD, box.x + 18, box.y + 28, INK, drive_name(*targets[i]), Align::Left, PLACES - 36);
		bar({ box.x + 18, box.y + 60, PLACES - 36, 6 }, *targets[i], 0);
		canvas.text(Font::Text, NOTE, box.x + 18, box.y + 94, INK, free_text(*targets[i]));
		canvas.unzoom();
	});

	const Drive &to = *targets[move_to_];
	const Box pane = { LIST, TOP, RIGHT - LIST, HEIGHT };
	canvas.fill(pane, theme_.surface, 1, radius());
	const Box face = { pane.x + 28, TOP + 28, 168, 224 };
	cover(canvas, face, *game, small_radius(), 0, false);
	const float x = face.x + face.w + 28, width = pane.x + pane.w - 28 - x;
	canvas.text(Font::Text, NOTE, x, TOP + 46, DIM, texts_.get("game_move"));
	const int lines = canvas.paragraph(Font::DisplayExtraBold, TITLE, x, TOP + 82, INK, game->name, width, 2);
	canvas.text(Font::Text, BODY, x, TOP + 88 + 44 * static_cast<float>(lines), DIM, size_text(*game));
	const bool fits = game->size_bytes <= to.free_bytes;
	const auto change = static_cast<int64_t>(game->size_bytes);
	float y = TOP + 300;
	for (const Drive &drive : drives_) {
		const bool from = moving_.starts_with(drive.root);
		if (!from && &drive != &to)
			continue;
		const uint64_t left = from ? drive.free_bytes + game->size_bytes : fits ? drive.free_bytes - game->size_bytes : 0;
		canvas.text(Font::TextSemiBold, BODY, pane.x + 28, y, INK, drive_name(drive), Align::Left, 340);
		canvas.text(Font::Text, BODY, pane.x + pane.w - 28, y, from || fits ? INK : WARM,
			from || fits ? texts_.get("move_left", { bytes_text(drive.free_bytes), bytes_text(left) }) : texts_.get("move_full"), Align::Right, 440);
		bar({ pane.x + 28, y + 24, pane.w - 56, 10 }, drive, from ? -change : change);
		y += 84;
	}
}

} // namespace x360
