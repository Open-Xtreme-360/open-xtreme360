// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/interface.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iterator>

#include "core/navigation.h"
#include "core/text.h"
#include "ui/style.h"

namespace x360 {
namespace {

uint32_t lighter(uint32_t color, uint32_t by)
{
	uint32_t result = 0;
	for (int shift = 0; shift < 24; shift += 8)
		result |= std::min(255u, (color >> shift & 0xFF) + by) << shift;
	return result;
}

} // namespace

// A step above the surface, for what sits on it, and one more for the marks on that.
uint32_t Interface::raised() const { return lighter(theme_.surface, 18); }
uint32_t Interface::track() const { return lighter(theme_.surface, 41); }

Interface::Interface(Theme theme, std::vector<LanguageFile> languages, std::string console_language, Settings settings)
	: theme_(std::move(theme)), languages_(std::move(languages)), console_language_(std::move(console_language)), texts_({}, {}),
	  settings_(std::move(settings))
{
	const std::string &wanted = settings_.language.empty() ? console_language_ : settings_.language;
	for (size_t i = 0; i < languages_.size(); i++) {
		if (languages_[i].code == wanted)
			language_line_ = i;
	}
	texts_ = Texts(languages_[0].texts, languages_[language_line_].texts);
	list_notes();
}

bool Interface::covered() const { return transfers_open_ || panel_open_ || sheet_.open || dialog_ || name_ || picker_ || !news_open_.empty(); }

void Interface::go_to(Tab tab)
{
	tab_ = tab;
	games_opened_ = games_opened_ || tab == Games;
	inside_ = in_place_ = in_results_ = false;
	details_.clear();
	ring_placed_ = in_bar_ = false;
	if (!looking_for_.empty())
		look_for("");
	if (tab == Search) {
		query_.clear();
		keyboard_ = {};
		build_index();
		search();
	}
}

void Interface::say(const char *key, std::initializer_list<std::string_view> values)
{
	constexpr float SECONDS = 4;
	message_ = texts_.get(key, values);
	message_left_ = SECONDS;
	constexpr size_t SAID_MAX = 8;
	if (said_.size() < SAID_MAX)
		said_.push_back(key);
}

const Game *Interface::find(const std::string &path) const
{
	for (const Grid *const grid : { &games_, &apps_ }) {
		for (const Game &game : grid->games) {
			if (game.path == path)
				return &game;
		}
	}
	return nullptr;
}

void Interface::set_library(const std::vector<Game> &games)
{
	const auto fill = [&](Grid &grid, bool apps) {
		const std::string selected = grid.selected < grid.shown.size() ? grid.shown[grid.selected]->path : "";
		grid.games.clear();
		std::copy_if(games.begin(), games.end(), std::back_inserter(grid.games),
			[apps](const Game &game) { return is_app(game) == apps; });
		arrange(grid, selected);
	};
	fill(games_, false);
	fill(apps_, true);
	list_plugin_apps();
	library_changed_ = true;
	home_selected_ = std::min(home_selected_, home_tiles().size() - 1);
	if (!details_.empty() && !find(details_))
		details_.clear();
	if (tab_ == Search) {
		build_index();
		search();
	}
}

Request Interface::update(uint16_t pressed)
{
	Request request;
	request.save_profiles = std::exchange(profiles_changed_, false);
	if (mapping_) {
		// Another controller's, as this one's are kept from everything.
		if (pressed & BUTTON_B)
			stop_mapping();
		return request;
	}
	if (testing()) {
		// Every other button only lights up.
		if (pressed & BUTTON_B)
			inside_ = false;
		return request;
	}
	if (pressed)
		quiet_ = 0;
	if (!news_open_.empty()) {
		update_release(pressed, request);
	} else if (dialog_) {
		update_dialog(pressed, request);
	} else if (name_) {
		update_name(pressed, request);
	} else if (sheet_.open) {
		update_sheet(pressed, request);
	} else if (picker_) {
		update_picker(pressed, request);
	} else if (panel_open_) {
		update_panel(pressed, request);
	} else if (transfers_open_) {
		update_transfers(pressed, request);
	} else if (pressed & BUTTON_RIGHT_THUMB && !coming_.empty()) {
		transfers_open_ = true;
		transfer_ = 0;
	} else if (pressed & BUTTON_BACK) {
		open_menu();
	} else if (!details_.empty()) {
		update_details(pressed, request);
	} else if (pressed & (BUTTON_RIGHT_SHOULDER | BUTTON_LEFT_SHOULDER)) {
		go_to(static_cast<Tab>((tab_ + (pressed & BUTTON_RIGHT_SHOULDER ? 1 : TAB_COUNT - 1)) % TAB_COUNT));
	} else if (pressed & BUTTON_START && !options(tab_).empty()) {
		panel_open_ = true;
		panel_line_ = 0;
	} else {
		switch (tab_) {
		case Files: update_files(pressed, request); break;
		case Plugins: update_plugins(pressed, request); break;
		case Setup: update_setup(pressed, request); break;
		case Search: update_search(pressed, request); break;
		default: update_games(pressed, request); break;
		}
	}
	// Left before A confirmed it.
	if (look_before_ && !(tab_ == Setup && section_ == Look && inside_))
		undo_look();
	want_files(request);
	if (library_changed_ && !to_play_.empty())
		request.play = came_to_play();
	library_changed_ = false;
	if (std::exchange(off_due_, false))
		request.power = Power::Off;
	request.games_opened = std::exchange(games_opened_, false);
	return request;
}

std::string Interface::bytes_text(uint64_t bytes) const
{
	const bool large = bytes >= 1'000'000'000, small = bytes < 1'000'000;
	if (small)
		return std::to_string(bytes ? std::max<uint64_t>(1, bytes / 1000) : 0) + " KB";
	const uint64_t tenths = bytes / (large ? 100'000'000 : 100'000);
	std::string text = std::to_string(tenths / 10);
	if (large && tenths < 1000)
		text += texts_.get("decimal_point") + std::to_string(tenths % 10);
	return text + (large ? " GB" : " MB");
}

std::string Interface::size_text(const Game &game) const { return game.size_bytes ? bytes_text(game.size_bytes) : "…"; }

std::string Interface::drive_name(const Drive &drive) const
{
	switch (drive.kind) {
	case Drive::Internal: return texts_.get("files_internal");
	case Drive::HardDrive: return texts_.get("files_hdd");
	case Drive::External: return texts_.get("files_external");
	case Drive::Usb: return texts_.get("files_usb", { std::to_string(drive.number) });
	case Drive::System: break;
	}
	return texts_.get("settings_system");
}

std::string Interface::free_text(const Drive &drive) const 
{
	return drive.unreadable ? texts_.get("drive_unreadable") : texts_.get("files_free", { bytes_text(drive.free_bytes) });
}

void Interface::ring(const Box &tile, size_t at, float seconds)
{
	if (!ring_placed_) {
		tile_ring_ = {};
		zoom_ = { at, at };
	}
	if (at != zoom_.at) {
		const float back = at == zoom_.left ? zoom_.out : 0;
		zoom_ = { at, zoom_.at, back, zoom_.in };
	}
	approach(zoom_.in, 1, seconds, 0.004f);
	approach(zoom_.out, 0, seconds, 0.004f);
	ring_placed_ = true;
	ring_ = tile_ring_.follow(zoomed(tile, at), 0, frame_, seconds);
}

Box Interface::zoomed(const Box &box, size_t at) const
{
	constexpr float MORE = 0.05f, MOST = 14; // less than what's between two
	const float in = at == zoom_.at ? zoom_.in : at == zoom_.left ? zoom_.out : 0;
	const float more = in * std::min(MORE, MOST / std::max(box.w, box.h));
	return { box.x - box.w * more / 2, box.y - box.h * more / 2, box.w * (1 + more), box.h * (1 + more) };
}

// A light around what's chosen rather than a line, weaker as it goes.
void Interface::halo(Canvas &canvas, const Box &box, uint32_t color) const
{
	constexpr int LAYERS = 6;
	constexpr float EACH = 1.5f, MOST = 0.2f;
	for (int i = 1; i <= LAYERS; i++) {
		const float left = 1 - static_cast<float>(i - 1) / LAYERS, by = EACH * static_cast<float>(i);
		canvas.outline(box.grown(by), color, outer(radius(), by), EACH, MOST * left * left);
	}
}

void Interface::focus(Canvas &canvas, const Box &box) const { halo(canvas, box, covered() ? EDGE : theme_.accent); }

// Its color comes as the knob goes over.
void Interface::toggle(Canvas &canvas, const Box &track, bool on, bool lit, Elastic &knob) const
{
	const uint32_t ink = text_color_on(theme_.accent), off = lit ? ink : EDGE;
	const float size = track.h * 0.64f, edge = (track.h - size) / 2, across = track.w - track.h;
	const Box now = knob.follow({ edge + (on ? across : 0), edge, size, size }, 0, frame_, seconds_);
	const float share = std::clamp((now.x + now.w / 2 - track.h / 2) / across, 0.0f, 1.0f);
	if (share < 1)
		canvas.outline(track, off, round(track.h / 2), track.h / 14, 1 - share);
	if (share > 0)
		canvas.fill(track, lit ? ink : theme_.accent, share, round(track.h / 2));
	canvas.fill({ track.x + now.x, track.y + now.y, now.w, now.h }, share < 0.5f ? off : lit ? theme_.accent : ink, 1, round(size / 2));
}

void Interface::draw_ring(Canvas &canvas, float across, float down) const
{
	focus(canvas, { ring_.x + across, ring_.y + down, ring_.w, ring_.h });
}

void Interface::meter(Canvas &canvas, const Box &box, float share, uint32_t color) const
{
	canvas.fill(box, track(), 1, box.h / 2);
	if (share > 0)
		canvas.fill({ box.x, box.y, std::max(box.h, box.w * std::min(share, 1.0f)), box.h }, color, 1, box.h / 2);
}

void Interface::button(Canvas &canvas, const Box &box, const std::string &text, bool on) const
{
	canvas.fill(box, on ? theme_.accent : raised(), 1, small_radius());
	canvas.text(Font::TextSemiBold, 20, box.x + box.w / 2, box.y + box.h / 2, on ? text_color_on(theme_.accent) : INK, text, Align::Center, box.w - 16);
}

void Interface::draw(const Status &status, float width, float seconds)
{
	Canvas canvas(width);
	art_ = status.art;
	frame_++;
	seconds_ = seconds;
	follow_downloads(seconds);
	follow_speed(seconds);
	follow_off(seconds);
	approach(transfers_shown_, transfers_open_ ? 1 : 0, seconds, 0.004f);
	follow_mapping(status, seconds);
	watch_news(seconds);
	canvas.gradient({ 0, 0, 1280, 720 }, theme_.background_top, theme_.background_bottom);
	const Game *const details = find(details_);
	const int mark = canvas.mark();
	if (transfers_shown_ >= 1) {
		// It covers them whole.
	} else if (details) {
		draw_details(canvas, *details, status);
	} else {
		switch (tab_) {
		case Home: draw_home(canvas, status, seconds); break;
		case Files: draw_files(canvas, seconds); break;
		case Plugins: draw_plugins(canvas, seconds); break;
		case Setup: draw_setup(canvas, status); break;
		case Search: draw_search(canvas); break;
		default: draw_grid(canvas, grid(), status, seconds); break;
		}
	}
	enter_screen(canvas, mark, seconds);
	draw_transfers(canvas, seconds);
	draw_bar(canvas, status);
	// The menu would cover the hints.
	const bool menu = sheet_.open && sheet_.shows_status && !dialog_;
	if (!menu)
		draw_hints(canvas, status);
	draw_panel(canvas, seconds);
	draw_sheet(canvas, status, seconds);
	if (menu)
		draw_hints(canvas, status);
	if (picker_)
		draw_picker(canvas);
	if (name_)
		draw_name(canvas);
	if (dialog_)
		draw_dialog(canvas);
	if (!news_open_.empty())
		draw_release(canvas);
	draw_message(canvas, seconds);
}

// The new screen comes in over the background, and the bar and the hints stay.
void Interface::enter_screen(Canvas &canvas, int mark, float seconds)
{
	constexpr float LASTS[] = { 0.12f, 0.2f, 0.34f }, SLIDE = 70, START_SIZE = 0.95f;
	enum { AT_ONCE, FADE, GROW = 3 };
	if (tab_ != drawn_tab_ || details_ != drawn_details_) {
		// Round the end, the search is beside the start.
		const bool next = tab_ != drawn_tab_ ? (tab_ - drawn_tab_ + TAB_COUNT) % TAB_COUNT <= TAB_COUNT / 2 : !details_.empty();
		entering_side_ = next ? 1.0f : -1.0f;
		entering_ = 0;
		drawn_tab_ = tab_;
		drawn_details_ = details_;
	}
	const float lasts = LASTS[theme_.transition_speed];
	if (theme_.transition == AT_ONCE || entering_ >= lasts) {
		entering_ = 1; // over, even if the next theme's lasts longer
		return;
	}
	entering_ += std::min(seconds, 1.0f / 30);
	const float left = 1 - std::min(entering_ / lasts, 1.0f), still = left * left * left;
	canvas.enter(mark, 1 - still, theme_.transition == FADE || theme_.transition == GROW ? 0 : SLIDE * still * entering_side_,
		theme_.transition == GROW ? 1 - (1 - START_SIZE) * still : 1);
}

void Interface::draw_bar(Canvas &canvas, const Status &status) const
{
	constexpr float DISC = 50; // the drive's place, at the end
	constexpr float MIDDLE = 60, SIZE = 21, SIZE_HERE = 28, GAP_MAX = 42;
	const auto key = [&](float x, const char *name) {
		const float width = Canvas::text_width(Font::TextSemiBold, 16, name) + 20;
		canvas.outline({ x, MIDDLE - 14, width, 28 }, KEY_EDGE, 8, 2);
		canvas.text(Font::TextSemiBold, 16, x + 10, MIDDLE, DIM, name);
		return width;
	};
	float x = LEFT;
	x += key(x, "LB") + 30;
	// The names share the room there is up to the clock, whatever the language.
	const float end = RIGHT - DISC - Canvas::text_width(Font::DisplayBold, 24, status.clock) - 40;
	float names = 0;
	for (int i = 0; i < Search; i++)
		names += Canvas::text_width(i == tab_ ? Font::DisplayExtraBold : Font::Text, i == tab_ ? SIZE_HERE : SIZE, texts_.get(TAB_NAMES[i]));
	const float search = tab_ == Search ? 32 : 24, key_width = Canvas::text_width(Font::TextSemiBold, 16, "RB") + 20;
	const float gap = std::min((end - x - names - search - key_width) / (Search + 1), GAP_MAX);
	for (int i = 0; i < Search; i++) {
		const bool here = i == tab_;
		x += canvas.text(here ? Font::DisplayExtraBold : Font::Text, here ? SIZE_HERE : SIZE, x, MIDDLE, here ? INK : TAB_DIM, texts_.get(TAB_NAMES[i])) + gap;
	}
	const bool here = tab_ == Search;
	const float size = search, reach = size * 0.29f, middle = x + size * 0.44f;
	const uint32_t color = here ? INK : TAB_DIM;
	canvas.ring(middle, MIDDLE - size * 0.06f, reach, color, here ? 4.2f : 2.4f);
	canvas.line({ { middle + reach * 0.75f, MIDDLE - size * 0.06f + reach * 0.75f }, { middle + size * 0.42f, MIDDLE + size * 0.36f } }, color,
		here ? 4.2f : 2.4f);
	key(x + size + gap, "RB");

	canvas.text(Font::DisplayBold, 24, RIGHT - DISC, MIDDLE, INK, status.clock, Align::Right);
	constexpr float RADIUS = 15, AT = RIGHT - RADIUS;
	if (status.disc == DiscDrive::Disc) {
		canvas.circle(AT, MIDDLE, RADIUS, theme_.accent);
		canvas.circle(AT, MIDDLE, 4.5f, theme_.background_top);
	} else if (status.disc == DiscDrive::Empty) {
		canvas.ring(AT, MIDDLE, RADIUS - 1, INK, 2);
		canvas.ring(AT, MIDDLE, 3.5f, INK, 2);
	} else if (status.disc == DiscDrive::Open) {
		// As on the button that opens it.
		canvas.line({ { AT - 11, MIDDLE + 3 }, { AT, MIDDLE - 9 }, { AT + 11, MIDDLE + 3 }, { AT - 11, MIDDLE + 3 } }, INK, 2.4f);
		canvas.line({ { AT - 11, MIDDLE + 10 }, { AT + 11, MIDDLE + 10 } }, INK, 2.4f);
	}
}

bool Interface::b_closes() const
{
	if (!news_open_.empty() || transfers_open_ || mapping_ || testing() || dialog_ || name_ || sheet_.open || picker_ || panel_open_ || !details_.empty())
		return true;
	return tab_ != Home && !(tab_ == Files && settings_.files_by_folder && !panes_[side_].folder.empty());
}

void Interface::draw_hints(Canvas &canvas, const Status &status) const
{
	constexpr float MIDDLE = 672;
	constexpr uint32_t GREEN = 0x5FD17C, RED = 0xF0776A, BLUE = 0x6DB3FF, YELLOW = 0xF2CF4A, GRAY = 0xC3CBC7;
	float x = LEFT;
	const auto hint = [&](const char *button, uint32_t color, const char *text) {
		const bool letter = !button[1];
		const float size = letter ? 17 : 14, width = letter ? 28 : Canvas::text_width(Font::DisplayExtraBold, size, button) + 20;
		canvas.fill({ x, MIDDLE - 14, width, 28 }, color, 1, 14);
		canvas.text(Font::DisplayExtraBold, size, x + width / 2, MIDDLE, 0x0D100F, button, Align::Center);
		x += width + 10;
		x += canvas.text(Font::Text, 18, x, MIDDLE, HINT, texts_.get(text)) + 30;
	};
	// With the time it takes going round it.
	const auto close = [&](const char *text) {
		if (status.holding_b > 0)
			canvas.arc(x + 14, MIDDLE, 18.5f, RED, 4, status.holding_b);
		hint("B", RED, text);
	};
	if (testing()) {
		close("action_back");
		return;
	}
	if (!news_open_.empty()) {
		hint("A", GREEN, "action_choose");
		close("action_back");
		return;
	}
	if (dialog_) {
		hint("A", GREEN, "action_choose");
		close("action_cancel");
		return;
	}
	if (name_) {
		hint("A", GREEN, "search_type");
		hint("X", BLUE, "search_erase");
		if (name_->address)
			hint("Y", YELLOW, name_->keyboard.set == Keyboard::Small ? "keys_capitals" : name_->keyboard.set == Keyboard::Capitals ? "keys_symbols" : "keys_letters");
		hint("START", GRAY, "action_done");
		close("action_cancel");
		return;
	}
	if (sheet_.open) {
		hint("A", GREEN, "action_choose");
		close("options_close");
		return;
	}
	if (picker_) {
		hint("LB RB", GRAY, "picker_hue");
		hint("A", GREEN, "picker_use");
		close("action_cancel");
		return;
	}
	if (panel_open_) {
		hint("LB RB", GRAY, "options_change");
		hint("Y", YELLOW, "options_reset");
		close("options_close");
		return;
	}
	if (transfers_open_) {
		if (const Download *const chosen = transfer_ < coming_.size() ? coming(coming_[transfer_]) : nullptr) {
			hint("A", GREEN, chosen->state == Download::Paused || chosen->state == Download::Failed || chosen->state == Download::Retrying ? "download_resume" : "download_pause");
			hint("X", BLUE, "download_cancel");
		} else if (!coming_.empty()) {
			hint("A", GREEN, "action_choose");
		}
		close("options_close");
		return;
	}
	if (find(details_)) {
		hint("A", GREEN, "action_choose");
		close("action_back");
		return;
	}
	const Game *const game = tab_ <= Apps ? selected_game() : nullptr;
	switch (tab_) {
	case Home:
	case Games:
	case Apps:
		if (in_bar_) {
			hint("A", GREEN, "search_type");
			if (!looking_for_.empty())
				hint("X", BLUE, "search_clear");
			break;
		}
		if (game && game->server) {
			hint("A", GREEN, "action_choose");
			break;
		}
		if (game)
			hint("A", GREEN, tab_ == Apps ? "action_open" : "action_play");
		else if (tab_ == Home)
			hint("A", GREEN, "action_open");
		if (game && tab_ == Games)
			hint("X", BLUE, "action_favorite");
		if (game)
			hint("Y", YELLOW, "action_details");
		break;
	case Files:
		if (settings_.files_by_folder) {
			hint("A", GREEN, "action_open");
			hint("X", BLUE, "action_copy");
			hint("Y", YELLOW, "action_more");
		} else if (const Drive *const drive = place(); drive && !drive->unreadable) {
			const bool usb = drive->kind == Drive::Usb || drive->kind == Drive::External;
			if (!in_place_)
				hint("A", GREEN, "action_open");
			else if (usb)
				hint("A", GREEN, "action_mark");
			else if (drive->kind == Drive::HardDrive)
				hint("A", GREEN, "action_details");
			if (usb)
				hint("X", BLUE, "action_copy");
		}
		break;
	case Plugins:
		if (!plugins_.empty())
			hint("A", GREEN, plugins_[plugin_].installed ? "action_choose" : "plugin_install");
		if (!plugins_.empty())
			hint("Y", YELLOW, "action_details");
		hint("X", BLUE, "plugins_look");
		break;
	case Setup:
		if (mapping_)
			break;
		if (section_ == Network && inside_)
			hint("A", GREEN, network_line_ == 2 ? "assistants_change" : network_line_ ? "ftp_change" : settings_.ftp ? "ftp_turn_off" : "ftp_turn_on");
		else if (section_ == Look || section_ == Tongue || section_ == General || section_ == Network)
			hint("A", GREEN, "action_choose");
		else if (section_ == Controllers && !status.pads.empty())
			hint("A", GREEN, "pad_test");
		else if (section_ == News && !inside_)
			hint("A", GREEN, "news_browse");
		if (section_ == Controllers && !inside_ && can_map())
			hint("Y", YELLOW, "pad_map");
		if (section_ == Look && inside_ && !look_line_ && theme_at_ < themes_.size() && !themes_[theme_at_].file.empty())
			hint("Y", YELLOW, "action_delete");
		// Once something of one's own is confirmed, until it's a theme.
		if (can_save_look())
			hint("X", BLUE, "look_save");
		if (section_ == System && update_.state == UpdateStatus::Available)
			hint("A", GREEN, "update_now");
		else if (section_ == System && (update_.state <= UpdateStatus::Current || update_.state == UpdateStatus::Failed) && update_.state != UpdateStatus::Checking)
			hint("A", GREEN, "update_look");
		if (section_ == System)
			hint("X", BLUE, status.bad_memory ? "system_check_again" : "system_check"), hint("Y", YELLOW, "events_save");
		break;
	default:
		hint("A", GREEN, in_results_ ? "action_open" : "search_type");
		if (!in_results_)
			hint("X", BLUE, "search_erase");
		else if (result_ < results_.size() && entries_[results_[result_]].kind <= Result::AnApp)
			hint("Y", YELLOW, "action_details");
		break;
	}
	if (tab_ != Home)
		close("action_back");
	if (tab_ <= Files)
		hint("START", GRAY, "options");
	if (!mapping_)
		hint("BACK", GRAY, "menu");
	// A copy goes on whatever the screen.
	if (progress_ && !progress_->finished && progress_->total && tab_ != Files && RIGHT - x > 200) {
		const float share = static_cast<float>(progress_->done) / static_cast<float>(progress_->total);
		canvas.text(Font::Text, 16, RIGHT - 130, MIDDLE, DIM, texts_.get("files_copying_short"), Align::Right, RIGHT - x - 130);
		meter(canvas, { RIGHT - 118, MIDDLE - 4, 118, 8 }, share, theme_.accent);
		return;
	}
	// RS opens it.
	if (const Download *const main = main_download(); main && RIGHT - x > 240) {
		constexpr const char *WORDS[] = { "download_wait", "download_short", "download_network", "download_paused", "download_stopped" };
		const float share = main->total ? static_cast<float>(static_cast<double>(main->done) / static_cast<double>(main->total)) : 0;
		meter(canvas, { RIGHT - 90, MIDDLE - 4, 90, 8 }, share, main->state == Download::Running ? theme_.accent : DIM);
		const float words = canvas.text(Font::Text, 16, RIGHT - 102, MIDDLE, main->state == Download::Failed ? STAR : DIM, texts_.get(WORDS[main->state]), Align::Right, RIGHT - x - 160);
		const Box key = { RIGHT - 102 - words - 46, MIDDLE - 12, 36, 24 };
		canvas.outline(key, KEY_EDGE, 8, 2);
		canvas.text(Font::TextSemiBold, 13, key.x + key.w / 2, MIDDLE, DIM, "RS", Align::Center);
		return;
	}
	// The console's memory, while there's nothing else to follow.
	if (!status.memory_total || RIGHT - x < 220)
		return;
	constexpr float NEARLY_FULL = 0.9f;
	const float share = static_cast<float>(status.memory_used) / static_cast<float>(status.memory_total);
	const float words = canvas.text(Font::Text, 16, RIGHT, MIDDLE, DIM,
		texts_.get("memory_used", { std::to_string(status.memory_used >> 20), std::to_string(status.memory_total >> 20) }), Align::Right);
	meter(canvas, { RIGHT - words - 76, MIDDLE - 3, 64, 6 }, share, share > NEARLY_FULL ? WARM : DIM);
}

} // namespace x360
