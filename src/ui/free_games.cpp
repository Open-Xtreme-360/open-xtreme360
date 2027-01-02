// SPDX-License-Identifier: GPL-3.0-or-later
// The free games, in Plug-ins: all of them on the left, and on the right who made the chosen one, under what license and where
// it's from, with a code for a phone to open its page.
#include <algorithm>

#include "core/navigation.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr float TOP = 116, ROW = 62, PITCH = 70, LIST = 560, ASIDE = LEFT + LIST + 28, HIGH = 482;
constexpr size_t SHOWN = 7;

} // namespace

void Interface::set_free_games(std::vector<FreeGame> games)
{
	const std::string selected = free_game_ < free_games_.size() ? free_games_[free_game_].id : "";
	const size_t before = before_plugins();
	free_games_ = std::move(games);
	const auto same = std::find_if(free_games_.begin(), free_games_.end(), [&](const FreeGame &game) { return game.id == selected; });
	free_game_ = same == free_games_.end() ? 0 : static_cast<size_t>(same - free_games_.begin());
	// What was chosen among the plug-ins stays so, but for the first, where nobody has moved yet.
	if (plugin_ && before != before_plugins())
		plugin_ = before ? plugin_ - 1 : plugin_ + 1;
	in_free_games_ &= !free_games_.empty();
}

// As the library has it, which takes an emulator for its console to be on.
const Game *Interface::on_drive(const FreeGame &game) const
{
	const auto found = std::find_if(games_.games.begin(), games_.games.end(), [end = "/Roms/" + game.path()](const Game &one) { return one.path.ends_with(end); });
	return found == games_.games.end() ? nullptr : &*found;
}

bool Interface::plays(const std::string &system) const
{
	return std::any_of(plugins_.begin(), plugins_.end(), [&](const PluginRow &row) {
		return row.installed && is_on(row.plugin) && std::any_of(row.plugin.systems.begin(), row.plugin.systems.end(), [&](const RomSystem &one) { return one.name == system; });
	});
}

void Interface::update_free_games(uint16_t pressed, Request &request)
{
	if (pressed & BUTTON_B) {
		in_free_games_ = cards_placed_ = false;
		return;
	}
	free_game_ = move_along(free_game_, free_games_.size(), pressed, BACKWARD, FORWARD);
	const FreeGame &game = free_games_[free_game_];
	if (!(pressed & BUTTON_A))
		return;
	if (!game.here) {
		if (plugin_status_.state == PluginStatus::Idle)
			request.install_plugin = FREE_GAME + game.id;
	} else if (const Game *const here = on_drive(game)) {
		play(*here, request);
	} else {
		say(plays(game.system) ? "free_soon" : "free_needs", { game.name });
	}
}

void Interface::draw_free_banner(Canvas &canvas, const Box &box, float share)
{
	constexpr uint32_t WORDS = 0xF3F5F4, LESS = 0xB4BBB8; // the picture is dark in any theme
	constexpr float ROOM = 290;
	begin_surface(canvas, box, share);
	if (free_picture_)
		canvas.image(box, *free_picture_, radius());
	canvas.text(Font::DisplayExtraBold, TITLE, box.x + 28, box.y + 62, free_picture_ ? WORDS : INK, texts_.get("free_games"), Align::Left, ROOM);
	(void)canvas.paragraph(Font::Text, NOTE, box.x + 28, box.y + 98, free_picture_ ? LESS : DIM, texts_.get("free_note"), ROOM, 4);
	canvas.unzoom();
}

void Interface::draw_free_games(Canvas &canvas, float seconds)
{
	const float last = std::max(0.0f, static_cast<float>(free_games_.size()) - static_cast<float>(SHOWN));
	approach(free_scroll_, std::clamp(static_cast<float>(free_game_) - static_cast<float>(SHOWN / 2), 0.0f, last), seconds, 0.004f);
	canvas.clip({ LEFT, TOP, LIST, HIGH });
	for (size_t i = 0; i < free_games_.size(); i++) {
		const Box row = { LEFT, TOP + (static_cast<float>(i) - free_scroll_) * PITCH, LIST, ROW };
		if (row.y > TOP + HIGH || row.y + ROW < TOP)
			continue;
		const FreeGame &game = free_games_[i];
		const bool here = i == free_game_;
		const uint32_t ink = here ? text_color_on(theme_.accent) : INK;
		canvas.fill(row, here ? theme_.accent : theme_.surface, 1, small_radius());
		canvas.text(Font::TextSemiBold, BODY, row.x + 22, row.y + ROW / 2, ink, game.name, Align::Left, 300);
		const float middle = row.y + ROW / 2;
		if (plugin_status_.state == PluginStatus::Installing && plugin_status_.id == FREE_GAME + game.id)
			canvas.text(Font::TextSemiBold, NOTE, row.x + LIST - 22, middle, ink, std::to_string(plugin_status_.percent) + "%", Align::Right);
		else
			canvas.text(Font::Text, NOTE, row.x + LIST - 22, middle, here ? ink : DIM, game.here ? texts_.get("free_on_console") : game.system, Align::Right, 200);
	}
	canvas.unclip();

	const FreeGame &game = free_games_[free_game_];
	const Box box = { ASIDE, TOP, RIGHT - ASIDE, HIGH };
	const float x = box.x + 28, width = box.w - 56;
	canvas.fill(box, theme_.surface, 1, radius());
	canvas.text(Font::DisplayExtraBold, TITLE, x, TOP + 44, INK, game.name, Align::Left, width);
	canvas.text(Font::TextSemiBold, BODY, x, TOP + 82, INK, texts_.get("free_by", { game.author }), Align::Left, width);
	canvas.text(Font::Text, NOTE, x, TOP + 110, DIM, game.system + "  ·  " + bytes_text(game.file.bytes) + "  ·  " + game.license, Align::Left, width);
	(void)canvas.paragraph(Font::Text, BODY, x, TOP + 154, INK, game.note(language()), width, 4);
	if (code_of_ != game.source) {
		code_of_ = game.source;
		code_ = make_qr_code(game.source);
	}
	constexpr float SQUARE = 4;
	const float side = static_cast<float>(code_.size + 8) * SQUARE, y = TOP + HIGH - 28 - side;
	canvas.qr_code(code_, x, y, SQUARE, std::min(small_radius(), 8.0f));
	canvas.text(Font::TextSemiBold, BODY, x + side + 20, y + side / 2 - 30, INK, texts_.get("free_source"), Align::Left, width - side - 20);
	(void)canvas.paragraph(Font::Text, NOTE, x + side + 20, y + side / 2, DIM, game.source.substr(sizeof "https://" - 1), width - side - 20, 3);
}

} // namespace x360
