// SPDX-License-Identifier: GPL-3.0-or-later
// Kids mode: only the games an adult chose, until the PIN is typed. And the PIN's own keys.
#include <algorithm>
#include <cmath>

#include "core/navigation.h"
#include "core/pin.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

// Before the games: what turns it on, and its PIN.
enum { TURN_ON, ITS_PIN, FIRST_GAME };
constexpr size_t ACROSS = 6, WIDE = 4; // covers in a row, and how many are under what turns it on
constexpr size_t COLUMNS = 3, ERASE = 9, ZERO = 10, LEAVE = 11, KEYS = 12;
constexpr int TRIES = 5;
constexpr float WAITS = 30; // seconds, after that many wrong ones

} // namespace

size_t Interface::kids_games() const
{
	return static_cast<size_t>(std::count_if(games_.games.begin(), games_.games.end(), [](const Game &game) { return game.kids; }));
}

void Interface::ask_pin(const char *title, std::function<void(Request &, const std::string &)> run, const char *note)
{
	constexpr size_t FIVE = 4;
	pin_ = PinEntry{ texts_.get(title), note ? texts_.get(note) : "", "", FIVE, std::move(run) };
}

// Twice, as it can't be seen.
void Interface::create_pin(std::function<void(Request &)> then)
{
	ask_pin("pin_new", [this, then = std::move(then)](Request &, const std::string &first) {
		ask_pin("pin_again", [this, then, first](Request &request, const std::string &again) {
			if (again != first)
				return say("pin_different");
			settings_.kids_pin = lock_pin(first);
			request.save_settings = true;
			then(request);
		});
	}, "pin_new_note");
}

void Interface::set_kids(bool on, Request &request)
{
	settings_.kids = on;
	sheet_.open = panel_open_ = transfers_open_ = false;
	request.save_settings = request.list_library = true;
	home_selected_ = 0;
	go_to(Home);
	say(on ? "kids_is_on" : "kids_is_off");
}

void Interface::leave_kids()
{
	ask_pin("pin_enter", [this](Request &request, const std::string &pin) {
		if (opens(pin, settings_.kids_pin)) {
			pin_wrong_ = 0;
			return set_kids(false, request);
		}
		if (++pin_wrong_ >= TRIES) {
			pin_wrong_ = 0;
			pin_waits_ = WAITS;
		}
		say("pin_wrong");
		leave_kids();
	});
}

void Interface::update_pin(uint16_t pressed, Request &request)
{
	size_t &at = pin_->at;
	if (pressed & BUTTON_UP)
		at = (at + KEYS - COLUMNS) % KEYS;
	if (pressed & BUTTON_DOWN)
		at = (at + COLUMNS) % KEYS;
	if (pressed & BUTTON_LEFT)
		at = at % COLUMNS ? at - 1 : at + COLUMNS - 1;
	if (pressed & BUTTON_RIGHT)
		at = at % COLUMNS == COLUMNS - 1 ? at + 1 - COLUMNS : at + 1;
	if (pressed & BUTTON_B || (pressed & BUTTON_A && at == LEAVE)) {
		pin_.reset();
		return;
	}
	std::string &digits = pin_->digits;
	if ((pressed & BUTTON_X || (pressed & BUTTON_A && at == ERASE)) && !digits.empty())
		digits.pop_back();
	if (!(pressed & BUTTON_A) || at == ERASE || pin_waits_ > 0)
		return;
	digits += static_cast<char>(at == ZERO ? '0' : '1' + static_cast<char>(at));
	if (digits.size() < PIN_DIGITS)
		return;
	const PinEntry entry = *std::exchange(pin_, std::nullopt);
	entry.run(request, entry.digits);
}

void Interface::draw_pin(Canvas &canvas) const
{
	canvas.fill({ 0, 0, 1280, 640 }, 0x000000, 0.72f);
	constexpr float KEY = 78, GAP = 12, PAD = 54, DOT = 11;
	const float note = pin_->note.empty() ? 0 : 52;
	const Box BOX = { 640 - (3 * KEY + 2 * GAP) / 2 - PAD, 84 - note / 2, 3 * KEY + 2 * GAP + 2 * PAD, 528 + note };
	canvas.shadow(BOX, radius(), 100);
	canvas.fill(BOX, theme_.surface, 1, radius());
	const bool waits = pin_waits_ > 0;
	canvas.text(Font::DisplayBold, HEAD, 640, BOX.y + 42, waits ? WARM : INK, waits ? texts_.get("pin_wait", { std::to_string(static_cast<int>(std::ceil(pin_waits_))) }) : pin_->title, Align::Center, BOX.w - 32);
	// Two lines, each in the middle.
	if (note > 0) {
		const size_t cut = std::min(pin_->note.find('\n'), pin_->note.size());
		canvas.text(Font::Text, NOTE, 640, BOX.y + 76, DIM, std::string_view(pin_->note).substr(0, cut), Align::Center, BOX.w - 24);
		if (cut < pin_->note.size())
			canvas.text(Font::Text, NOTE, 640, BOX.y + 100, DIM, std::string_view(pin_->note).substr(cut + 1), Align::Center, BOX.w - 24);
	}
	for (size_t i = 0; i < PIN_DIGITS; i++) {
		const float x = 640 + (static_cast<float>(i) - 1.5f) * 44;
		if (i < pin_->digits.size())
			canvas.circle(x, BOX.y + 94 + note, DOT, INK);
		else
			canvas.ring(x, BOX.y + 94 + note, DOT - 1, EDGE, 2);
	}
	for (size_t i = 0; i < KEYS; i++) {
		const Box key = { BOX.x + PAD + static_cast<float>(i % COLUMNS) * (KEY + GAP), BOX.y + 138 + note + static_cast<float>(i / COLUMNS) * (KEY + GAP), KEY, KEY };
		const bool here = i == pin_->at;
		const uint32_t ink = here ? text_color_on(theme_.accent) : INK;
		canvas.fill(key, here ? theme_.accent : raised(), 1, small_radius());
		const float x = key.x + KEY / 2, y = key.y + KEY / 2;
		if (i == ERASE) {
			canvas.line({ { x + 14, y - 11 }, { x - 8, y - 11 }, { x - 18, y }, { x - 8, y + 11 }, { x + 14, y + 11 }, { x + 14, y - 11 } }, ink, 2.4f);
			canvas.line({ { x - 3, y - 4 }, { x + 5, y + 4 } }, ink, 2.4f);
			canvas.line({ { x + 5, y - 4 }, { x - 3, y + 4 } }, ink, 2.4f);
		} else if (i == LEAVE) {
			canvas.path_outline(ICON_CROSS, { x - 14.4f, y - 14.4f, 1.2f, 1.2f }, ink, 2.6f);
		} else {
			const char digit = static_cast<char>(i == ZERO ? '0' : '1' + static_cast<char>(i));
			canvas.text(Font::DisplayBold, TITLE, x, y, ink, std::string_view(&digit, 1), Align::Center);
		}
	}
}

void Interface::update_kids(uint16_t pressed, Request &request)
{
	const size_t count = games_.games.size(), last = count ? count - 1 : 0;
	size_t &at = kids_line_;
	at = std::min(at, FIRST_GAME + count - (count ? 1 : FIRST_GAME - ITS_PIN));
	if (pressed & BUTTON_LEFT && (at < FIRST_GAME ? at == TURN_ON : (at - FIRST_GAME) % ACROSS == 0)) {
		inside_ = false;
		return;
	}
	if (at < FIRST_GAME) {
		if (pressed & BUTTON_LEFT)
			at = TURN_ON;
		else if (pressed & BUTTON_RIGHT)
			at = ITS_PIN;
		else if (count && pressed & (BUTTON_DOWN | BUTTON_UP))
			at = FIRST_GAME + std::min(last, (pressed & BUTTON_UP ? last / ACROSS * ACROSS : 0) + (at == ITS_PIN ? WIDE : 0));
	} else {
		const size_t game = at - FIRST_GAME, above = game % ACROSS < WIDE ? TURN_ON : ITS_PIN;
		if (pressed & BUTTON_LEFT)
			at--;
		else if (pressed & BUTTON_RIGHT)
			at = FIRST_GAME + std::min(last, game + 1);
		else if (pressed & BUTTON_UP)
			at = game < ACROSS ? above : at - ACROSS;
		else if (pressed & BUTTON_DOWN)
			at = game / ACROSS == last / ACROSS ? above : FIRST_GAME + std::min(last, game + ACROSS);
	}
	if (pressed & BUTTON_Y && count)
		request.kids_all = kids_games() < count;
	if (!(pressed & BUTTON_A))
		return;
	if (at >= FIRST_GAME) {
		request.kids_game = games_.games[at - FIRST_GAME].path;
	} else if (at == ITS_PIN) {
		create_pin([this](Request &) { say("pin_saved"); });
	} else if (!kids_games()) {
		say("kids_choose_first");
		if (count)
			at = FIRST_GAME; // where it's done
	} else if (settings_.kids_pin.empty()) {
		create_pin([this](Request &r) { set_kids(true, r); });
	} else {
		set_kids(true, request);
	}
}

// The games by their covers: those that are for them in full color, and the others in the dark.
void Interface::draw_kids(Canvas &canvas)
{
	constexpr float GAP = 16, CARD = (INSIDE_WIDTH - (ACROSS - 1) * GAP) / ACROSS, TALL = CARD * 4 / 3, BUTTONS = 136, HEADER = 218, TOP = 246, END = 612;
	constexpr float FIRST_WIDTH = WIDE * (CARD + GAP) - GAP;
	const bool chosen = inside_ && !covered();
	button(canvas, { INSIDE, BUTTONS, FIRST_WIDTH, 52 }, texts_.get("kids_turn_on"), chosen && kids_line_ == TURN_ON);
	button(canvas, { INSIDE + FIRST_WIDTH + GAP, BUTTONS, INSIDE_WIDTH - FIRST_WIDTH - GAP, 52 }, texts_.get(settings_.kids_pin.empty() ? "kids_pin_create" : "kids_pin_change"), chosen && kids_line_ == ITS_PIN);
	const std::vector<Game> &all = games_.games;
	if (all.empty()) {
		canvas.text(Font::DisplayBold, HEAD, PANE + PANE_WIDTH / 2, 400, DIM, texts_.get("games_empty"), Align::Center);
		return;
	}
	const size_t at = inside_ && kids_line_ >= FIRST_GAME ? std::min(kids_line_ - FIRST_GAME, all.size() - 1) : SIZE_MAX;
	const float title = canvas.text(Font::DisplayBold, HEAD, INSIDE, HEADER, INK, texts_.get("kids_games"));
	const float count = canvas.text(Font::Text, BODY, INSIDE + title + 14, HEADER + 1, DIM, texts_.get("kids_count", { std::to_string(kids_games()), std::to_string(all.size()) }));
	if (at < all.size())
		canvas.text(Font::TextSemiBold, BODY, INSIDE + INSIDE_WIDTH, HEADER + 1, INK, all[at].name, Align::Right, INSIDE_WIDTH - title - count - 50);

	constexpr float PITCH = TALL + GAP, SIGHT = END - TOP, EDGE_ROOM = 10;
	const float row = static_cast<float>(at < all.size() ? at / ACROSS : 0) * PITCH, rows = static_cast<float>((all.size() - 1) / ACROSS + 1);
	const float wanted = std::clamp(kids_scroll_to_, row + TALL + EDGE_ROOM - SIGHT, std::max(0.0f, row - EDGE_ROOM));
	kids_scroll_to_ = std::clamp(wanted, 0.0f, std::max(0.0f, rows * PITCH - GAP + EDGE_ROOM - SIGHT));
	approach(kids_scroll_, kids_scroll_to_, seconds_);
	choose_card(kids_cards_, at);
	canvas.clip({ PANE, TOP - 10, PANE_WIDTH, SIGHT + 10 });
	const auto from = static_cast<size_t>(kids_scroll_ / PITCH) * ACROSS;
	kids_cards_.each(from, std::min(all.size(), from + 4 * ACROSS), [&](size_t i) {
		const Game &game = all[i];
		const Box box = { INSIDE + static_cast<float>(i % ACROSS) * (CARD + GAP), TOP + static_cast<float>(i / ACROSS) * PITCH - kids_scroll_, CARD, TALL };
		if (box.y > END)
			return;
		const float share = kids_cards_.of(i), corner = std::min(radius(), 12.0f);
		begin_card(canvas, box, share, 16);
		if (share > 0)
			canvas.shadow(box, corner, theme_.shadow);
		cover(canvas, box, game, corner, 0, true);
		if (!game.kids)
			canvas.fill(box, DARK, 0.68f - 0.3f * std::min(share, 1.0f), corner);
		const float x = box.x + CARD - 20, y = box.y + 20;
		if (game.kids) {
			canvas.circle(x, y, 13, theme_.accent);
			canvas.path_outline(ICON_CHECK, { x - 9.6f, y - 9.6f, 0.8f, 0.8f }, text_color_on(theme_.accent), 3);
		} else {
			canvas.ring(x, y, 11, INK, 2, 0.8f);
		}
		canvas.unzoom();
	});
	canvas.unclip();
}

} // namespace x360
