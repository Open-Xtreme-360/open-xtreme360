// SPDX-License-Identifier: GPL-3.0-or-later
// What opens over a screen: its options, sheets, questions and messages.
#include "ui/interface.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/cover_address.h"
#include "core/game_server.h"
#include "core/navigation.h"
#include "core/text.h"
#include "ui/style.h"

namespace x360 {

// Each screen's, its values' names by their keys. A choice applies at once.
std::vector<Interface::Option> Interface::options(Tab tab)
{
	static const std::vector<const char *> DIRECTIONS[] = { { "direction_az", "direction_za" }, { "direction_newest", "direction_oldest" },
		{ "direction_largest", "direction_smallest" }, { "direction_largest", "direction_smallest" } };
	Settings &s = settings_;
	const auto choice = [](const char *name, std::vector<const char *> values, auto &value) {
		return Option{ name, std::move(values), static_cast<int>(value),
			[&value](int to) { value = static_cast<std::remove_reference_t<decltype(value)>>(to); } };
	};
	switch (tab) {
	case Home: return { choice("option_home_side", { "home_recent", "home_favorites", "home_most_played" }, s.home_side) };
	case Games: {
		std::vector<Option> lines;
		lines.reserve(8);
		if (!s.servers.empty() || !coming_.empty())
			lines.push_back(choice("option_shown", { "shown_all", "shown_here", "shown_servers", "shown_coming" }, s.games_shown));
		lines.push_back(choice("option_layout", { "layout_covers", "layout_mosaic", "layout_showcase", "layout_list" }, s.layout));
		lines.push_back(choice("option_size", { "size_small", "size_medium", "size_large" }, s.size));
		lines.push_back(choice("option_sort", { "sort_name", "game_last_time", "game_play_time", "game_space" }, s.sort));
		lines.push_back(choice("option_direction", DIRECTIONS[static_cast<int>(s.sort)], s.reversed));
		lines.push_back(choice("option_favorites_first", { "state_no", "state_yes" }, s.favorites_first));
		lines.push_back(choice("option_group", { "group_none", "group_platform" }, s.by_platform));
		if (s.layout == Layout::Covers || s.layout == Layout::Mosaic)
			lines.push_back(choice("option_names", { "state_hide", "state_show" }, s.show_names));
		return lines;
	}
	case Apps:
		return { choice("option_layout", { "layout_blocks", "layout_list" }, s.apps_list),
			choice("option_sort", { "sort_name", "game_last_time" }, s.apps_sort) };
	case Files:
		return { choice("option_files_view", { "files_by_place", "files_by_folder" }, s.files_by_folder),
			choice("option_sort", { "option_size", "sort_name" }, s.files_by_name),
			choice("option_system_partitions", { "state_hidden", "state_visible" }, s.system_partitions) };
	default: return {};
	}
}

// Every change shows at once behind the panel.
void Interface::update_panel(uint16_t pressed, Request &request)
{
	std::vector<Option> lines = options(tab_);
	panel_line_ = move_along(panel_line_, lines.size(), pressed);
	const Settings before = settings_;
	const Option &line = lines[panel_line_];
	const int count = static_cast<int>(line.values.size());
	if (pressed & (BUTTON_RIGHT_SHOULDER | BUTTON_RIGHT))
		line.set((line.value + 1) % count);
	else if (pressed & (BUTTON_LEFT_SHOULDER | BUTTON_LEFT))
		line.set((line.value + count - 1) % count);
	if (pressed & BUTTON_Y) {
		// Only this screen's.
		settings_ = {};
		std::vector<int> values;
		for (const Option &option : options(tab_))
			values.push_back(option.value);
		settings_ = before;
		for (size_t i = 0; i < values.size() && i < options(tab_).size(); i++)
			options(tab_)[i].set(values[i]);
	}
	if (settings_ != before) {
		arrange_all();
		panel_line_ = std::min(panel_line_, options(tab_).size() - 1);
		home_selected_ = std::min(home_selected_, home_tiles().size() - 1);
		cards_placed_ = false;
		request.save_settings = true;
	}
	if (pressed & (BUTTON_B | BUTTON_START))
		panel_open_ = false;
}

void Interface::ask(std::string title, std::string text, std::string yes, std::function<void(Request &)> run, std::string no)
{
	dialog_ = Dialog{ std::move(title), std::move(text), std::move(yes), std::move(no), std::move(run), false };
}

void Interface::update_dialog(uint16_t pressed, Request &request)
{
	if (pressed & (BUTTON_LEFT | BUTTON_RIGHT))
		dialog_->on_yes = !dialog_->on_yes;
	if (pressed & BUTTON_B || (pressed & BUTTON_A && !dialog_->on_yes)) {
		dialog_.reset();
	} else if (pressed & BUTTON_A) {
		const Dialog dialog = *std::exchange(dialog_, std::nullopt);
		dialog.run(request);
	}
}

void Interface::ask_name(std::string title, std::string text, std::function<void(Request &, const std::string &)> run)
{
	name_ = NameEntry{ std::move(title), std::move(text), {}, {}, {}, false, std::move(run), false };
}

void Interface::ask_address(std::string title, std::function<void(Request &, const std::string &)> run, std::string now, std::string example, std::string start)
{
	if (now.empty())
		now = start;
	name_ = NameEntry{ std::move(title), std::move(now), std::move(example), std::move(start), {}, true, std::move(run), false };
}

void Interface::update_name(uint16_t pressed, Request &request)
{
	const bool address = name_->address;
	const size_t BYTES_MAX = address ? 200 : 42;
	for (const uint16_t direction : { BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT }) {
		if (pressed & direction)
			name_->keyboard.step(direction);
	}
	std::string &text = name_->text;
	if (pressed & BUTTON_A) {
		// Words start with a capital.
		const bool starts = !address && !name_->live && (text.empty() || text.back() == ' ');
		const size_t size = text.size();
		name_->keyboard.press(text, BYTES_MAX);
		if (name_->keyboard.at == Keyboard::CLEAR)
			text = name_->start;
		if (starts && text.size() > size && text.back() >= 'a' && text.back() <= 'z')
			text.back() = static_cast<char>(text.back() - 32);
	}
	if (pressed & BUTTON_X)
		Keyboard::erase(text);
	if (name_->live) {
		if (text != looking_for_)
			look_for(text);
		if (pressed & (BUTTON_B | BUTTON_START | BUTTON_LEFT_THUMB)) {
			name_.reset();
			in_bar_ = games_.shown.empty();
		}
		return;
	}
	if (pressed & BUTTON_Y && address)
		name_->keyboard.next_set();
	if (pressed & BUTTON_B) {
		name_.reset();
	} else if (pressed & BUTTON_START) {
		std::string wanted = text;
		while (wanted.ends_with(' '))
			wanted.pop_back();
		if (address)
			wanted = name_->start.empty() ? server_url(wanted) : covers_url(wanted);
		if (address ? wanted.empty() : !is_file_name(wanted))
			return say(address ? "address_invalid" : "name_invalid");
		const NameEntry entry = *std::exchange(name_, std::nullopt);
		entry.run(request, wanted);
	}
}

void Interface::open_sheet(Sheet sheet)
{
	sheet.open = true;
	sheet.shown = sheet.shows_status == sheet_.shows_status ? sheet_.shown : 0;
	sheet_ = std::move(sheet);
}

void Interface::update_sheet(uint16_t pressed, Request &request)
{
	sheet_.selected = move_along(sheet_.selected, sheet_.items.size(), pressed, BACKWARD, FORWARD);
	if (pressed & (BUTTON_B | BUTTON_BACK)) {
		sheet_.open = false;
	} else if (pressed & BUTTON_A && !sheet_.items.empty()) {
		sheet_.open = false;
		// A copy, as what it does may open another sheet.
		const std::function<void(Request &)> run = sheet_.items[sheet_.selected].run;
		if (run)
			run(request);
	}
}

// The launcher's own, for what the Xbox menu has in a smaller picture.
void Interface::open_menu()
{
	const auto leave = [this](const char *title, Power power) {
		return [this, title, power](Request &request) {
			if (!progress_ || progress_->finished)
				request.power = power;
			else
				ask(texts_.get(title), texts_.get("leave_while_copying"), texts_.get(title), [power](Request &r) { r.power = power; });
		};
	};
	Sheet sheet;
	sheet.shows_status = true;
	sheet.items = {
		{ texts_.get("menu_profile"), false, [](Request &request) { request.sign_in = true; } },
		{ texts_.get("menu_original"), false, leave("menu_original", Power::OriginalMenu) },
		{ texts_.get("menu_restart"), false, leave("menu_restart", Power::Restart) },
		{ texts_.get("menu_off"), true, leave("menu_off", Power::Off) },
	};
	// What leads out of it takes the PIN.
	if (settings_.kids) {
		sheet.items.erase(sheet.items.begin(), sheet.items.begin() + 2);
		sheet.items.insert(sheet.items.begin(), { texts_.get("kids_leave"), false, [this](Request &) { leave_kids(); } });
	}
	open_sheet(std::move(sheet));
}

// Where a panel slides in from the right, with a shade before it.
void Interface::draw_side(Canvas &canvas, float shown, bool left) const
{
	const Box box = left ? Box{ LEFT_PANEL * (shown - 1), 0, LEFT_PANEL, 720 } : Box{ 1280 - PANEL * shown, 0, PANEL, 720 };
	for (int i = 1; i <= 6; i++) {
		const float width = static_cast<float>(i) * 7;
		canvas.fill({ left ? box.x + box.w : box.x - width, 0, width, 720 }, 0x000000, 0.09f);
	}
	canvas.fill(box, theme_.background_bottom);
}

void Interface::draw_panel(Canvas &canvas, float seconds)
{
	approach(panel_shown_, panel_open_ ? 1 : 0, seconds, 0.004f);
	if (panel_shown_ <= 0)
		return;
	const std::vector<Option> lines = options(tab_);
	if (lines.empty())
		return;
	draw_side(canvas, panel_shown_);
	const float x = 1280 - PANEL * panel_shown_ + 32;
	canvas.text(Font::DisplayExtraBold, TITLE, x, 54, INK, texts_.get("options_title", { texts_.get(TAB_NAMES[tab_]) }), Align::Left, PANEL - 64);
	// Closer together when there are many, so that the last one is whole.
	constexpr float FIRST = 102, LAST = 684, GAP = 11;
	const float step = std::min(96.0f, (LAST - FIRST + GAP) / static_cast<float>(lines.size()));
	choose_card(panel_cards_, panel_line_);
	panel_cards_.each(0, lines.size(), [&](size_t i) {
		const Option &line = lines[i];
		const Box row = { x, FIRST + static_cast<float>(i) * step, PANEL - 64, step - GAP };
		const float middle = row.y + row.h / 2;
		begin_surface(canvas, row, panel_cards_.of(i), 16);
		canvas.text(Font::Text, NOTE, row.x + 20, middle - 21, DIM, texts_.get(line.name));
		canvas.text(Font::DisplayBold, HEAD, row.x + 20, middle + 4, INK, texts_.get(line.values[static_cast<size_t>(line.value)]), Align::Left,
			300);
		for (size_t v = 0; v < line.values.size(); v++)
			canvas.fill({ row.x + 20 + static_cast<float>(v) * 23, middle + 24, 18, 4 }, static_cast<int>(v) == line.value ? theme_.accent : track(panel_cards_.of(i)), 1, 2);
		canvas.unzoom();
	});
}

void Interface::draw_sheet(Canvas &canvas, const Status &status, float seconds)
{
	approach(sheet_.shown, sheet_.open ? 1 : 0, seconds, 0.004f);
	if (sheet_.shown <= 0)
		return;
	// The menu comes from the left, over the hints' side, and what's about the screen itself from the right.
	const bool left = sheet_.shows_status;
	draw_side(canvas, sheet_.shown, left);
	const float x = left ? LEFT_PANEL * (sheet_.shown - 1) + MARGIN : 1280 - PANEL * sheet_.shown + 32, width = PANEL - 64;
	float y = 102;
	if (sheet_.shows_status) {
		constexpr float RADIUS = 36, MIDDLE = 74;
		const bool someone = !status.profile.empty();
		canvas.circle(x + RADIUS, MIDDLE, RADIUS, someone && !status.avatar ? theme_.accent : raised());
		if (someone && status.avatar)
			canvas.image({ x, MIDDLE - RADIUS, 2 * RADIUS, 2 * RADIUS }, *status.avatar, RADIUS);
		else
			canvas.text(Font::DisplayExtraBold, TITLE, x + RADIUS, MIDDLE, someone ? text_color_on(theme_.accent) : DIM, someone ? first_letter(status.profile) : "?", Align::Center);
		const float name = x + 2 * RADIUS + 16;
		canvas.text(Font::DisplayExtraBold, HEAD, name, someone ? MIDDLE : MIDDLE - 13, INK, someone ? status.profile : texts_.get("menu_no_profile"), Align::Left, x + width - name);
		if (!someone)
			canvas.text(Font::Text, NOTE, name, MIDDLE + 16, DIM, texts_.get("menu_profile_choose"), Align::Left, x + width - name);
		y = 140;
	} else {
		if (const auto wide = sheet_.face ? own_art(*sheet_.face, Art::Wide) : std::nullopt) {
			constexpr float HEIGHT = 136, PART = HEIGHT / (PANEL * 9 / 16);
			canvas.image({ x - 32, 0, PANEL, HEIGHT }, *wide, 0, 0, { 0, (1 - PART) / 2 }, { 1, (1 + PART) / 2 }, 0.35f);
		}
		canvas.text(Font::DisplayExtraBold, TITLE, x, 54, INK, sheet_.title, Align::Left, width);
	}
	if (!sheet_.note.empty()) {
		y = 92 + 22 * Canvas::line_growth(NOTE) * static_cast<float>(canvas.paragraph(Font::Text, NOTE, x, 92, DIM, sheet_.facts, width, 3));
		y += 16 + 26 * Canvas::line_growth(BODY) * static_cast<float>(canvas.paragraph(Font::Text, BODY, x, y + 16, INK, sheet_.note, width, 5));
		if (!sheet_.steps.empty())
			canvas.text(Font::DisplayBold, HEAD, x, y + 34, INK, texts_.get("plugin_how_to_use"));
		y += 64;
		for (size_t i = 0; i < sheet_.steps.size(); i++) {
			canvas.text(Font::TextSemiBold, NOTE, x, y, theme_.accent, std::to_string(i + 1));
			y += 10 + 24.3f * Canvas::line_growth(NOTE) * static_cast<float>(canvas.paragraph(Font::Text, NOTE, x + 24, y, DIM, sheet_.steps[i], width - 24, 4));
		}
		// At the bottom, but for a list of servers: how each one does comes under it.
		if (sheet_.items.empty() || sheet_.items.front().server.empty())
			y = 720 - 32 - 68 * static_cast<float>(sheet_.items.size());
	}
	// A long list moves so that what's selected stays in sight.
	constexpr size_t ROWS = 8;
	const size_t first = sheet_.selected < ROWS ? 0 : sheet_.selected - ROWS + 1;
	for (size_t i = first; i < std::min(sheet_.items.size(), first + ROWS); i++) {
		const SheetItem &item = sheet_.items[i];
		const Box row = { x, y, width, 58 };
		const bool here = i == sheet_.selected && sheet_.open;
		canvas.fill(row, here ? theme_.accent : theme_.surface, 1, small_radius());
		const bool tried = !item.covers.empty() || !item.server.empty();
		const GameServer *const server = item.server.empty() ? nullptr : server_at(item.server);
		const CoversState state = !item.covers.empty() ? covers_state(item.covers) : server ? state_of(server->state) : CoversState::Trying;
		canvas.text(Font::TextSemiBold, BODY, row.x + 22, row.y + row.h / 2, here ? text_color_on(theme_.accent) : item.warns ? WARM : state_color(state), item.text,
			Align::Left, width - (tried ? 84 : 44));
		if (tried)
			draw_state(canvas, row.x + row.w - 30, row.y + row.h / 2, state);
		y += 68;
	}
	if (const SheetItem *const on = sheet_.items.empty() ? nullptr : &sheet_.items[sheet_.selected]; on && !(on->covers.empty() && on->server.empty())) {
		constexpr const char *STATES[] = { "covers_trying", "covers_works", "covers_empty", "covers_silent" };
		static constexpr const char *SERVER_STATES[] = { "server_looking", "server_games", "server_unreachable", "server_refused", "server_wrong" };
		const GameServer *const server = on->server.empty() ? nullptr : server_at(on->server);
		const std::string about = on->server.empty() ? texts_.get(STATES[static_cast<size_t>(covers_state(on->covers))])
			: texts_.get(SERVER_STATES[server ? server->state : GameServer::Looking], { std::to_string(server && server->index ? server->index->games.size() : 0) });
		y += 16 + 26 * Canvas::line_growth(BODY) * static_cast<float>(canvas.paragraph(Font::Text, BODY, x, y + 16, INK, about, width, 2));
		// All of it, as what tells two apart may not fit above.
		std::string_view rest = on->text;
		for (int line = 0; line < 5 && !rest.empty(); line++, y += 23) {
			size_t fits = 1;
			while (fits < rest.size() && Canvas::text_width(Font::Text, NOTE, rest.substr(0, fits + 1)) <= width)
				fits++;
			canvas.text(Font::Text, NOTE, x, y, DIM, rest.substr(0, fits));
			rest.remove_prefix(fits);
		}
	}
	if (!sheet_.shows_status)
		return;
	const auto fact = [&](float left, float top, const char *key, const std::string &value) {
		canvas.text(Font::Text, NOTE, left, top, DIM, texts_.get(key));
		canvas.text(Font::DisplayBold, HEAD, left, top + 28, INK, value);
	};
	if (status.heat) {
		fact(x, 572, "system_cpu", degrees(status.heat->cpu));
		const float more = 18 * (Canvas::line_growth(NOTE) - 1) / 0.2f;
		fact(x + 126 + more, 572, "system_gpu", degrees(status.heat->gpu));
		fact(x + 230 + more, 572, "system_memory", degrees(status.heat->memory));
	}
}

void Interface::draw_dialog(Canvas &canvas) const
{
	canvas.fill({ 0, 0, 1280, 640 }, 0x000000, 0.62f);
	const float LINE = 26 * Canvas::line_growth(BODY);
	constexpr float W = 680, INSIDE_W = W - 72, WASTED = 1.12f; // what the ends of the lines leave empty
	constexpr int USUAL = 2, MOST = 5;
	// Taller for a long text, as what it warns of can't be cut.
	const int lines = std::clamp(static_cast<int>(std::ceil(Canvas::text_width(Font::Text, BODY, dialog_->text) * WASTED / INSIDE_W)), USUAL, MOST);
	const float more = static_cast<float>(lines - USUAL) * LINE;
	const Box box = { 300, 230 - more / 2, W, 250 + more };
	canvas.shadow(box, radius(), 100);
	canvas.fill(box, theme_.surface, 1, radius());
	canvas.text(Font::DisplayExtraBold, TITLE, box.x + 36, box.y + 48, INK, dialog_->title, Align::Left, INSIDE_W);
	canvas.paragraph(Font::Text, BODY, box.x + 36, box.y + 92, DIM, dialog_->text, INSIDE_W, lines);
	button(canvas, { box.x + 36, box.y + 168 + more, 296, 54 }, dialog_->no.empty() ? texts_.get("action_cancel") : dialog_->no, !dialog_->on_yes);
	button(canvas, { box.x + 348, box.y + 168 + more, 296, 54 }, dialog_->yes, dialog_->on_yes);
}

void Interface::draw_name(Canvas &canvas) const
{
	// What's looked for is written in the bar, so only the keys are needed.
	if (name_->live) {
		constexpr Box KEYS = { RIGHT - 456 + 32, 104, 456, 482 };
		canvas.shadow(KEYS, radius(), 100);
		canvas.fill(KEYS, theme_.background_bottom, 1, radius());
		return draw_keys(canvas, KEYS.x + 32, KEYS.y + 32, name_->keyboard, true, {});
	}
	canvas.fill({ 0, 0, 1280, 640 }, 0x000000, 0.62f);
	constexpr Box BOX = { 412, 40, 456, 596 };
	canvas.shadow(BOX, radius(), 100);
	canvas.fill(BOX, theme_.background_bottom, 1, radius());
	const bool example = !name_->example.empty();
	canvas.text(Font::DisplayBold, HEAD, BOX.x + 32, BOX.y + (example ? 28 : 34), INK, name_->title, Align::Left, BOX.w - 64);
	const Box field = { BOX.x + 32, BOX.y + (example ? 50.0f : 62.0f), 392, example ? 54.0f : 62.0f };
	const float middle = field.y + field.h / 2;
	canvas.fill(field, theme_.surface, 1, radius());
	// Its end, where it's being typed, if all of it doesn't fit.
	std::string text = name_->text;
	// As a phone does with a password: only what was typed last.
	if (name_->address && settings_.hide_private) {
		size_t last = text.size();
		while (last && (static_cast<unsigned char>(text[--last]) & 0xC0) == 0x80)
			;
		std::string dots;
		for (size_t i = 0; i < last; i++) {
			if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
				dots += "•";
		}
		text = dots + text.substr(last);
	}
	size_t from = 0;
	for (size_t step = 128; step; step /= 2) {
		const size_t next = from + step - 1;
		if (next < text.size() && Canvas::text_width(Font::DisplayBold, HEAD, text.substr(next)) > field.w - 48)
			from = next + 1;
	}
	while (from < text.size() && (static_cast<unsigned char>(text[from]) & 0xC0) == 0x80)
		from++;
	const float width = canvas.text(Font::DisplayBold, HEAD, field.x + 20, middle, INK, text.substr(from), Align::Left, field.w - 40);
	canvas.fill({ field.x + 24 + width, middle - 17, 3, 34 }, theme_.accent);
	if (example)
		canvas.text(Font::Text, NOTE, BOX.x + 32, BOX.y + 123, DIM, name_->example, Align::Left, BOX.w - 64);
	draw_keys(canvas, BOX.x + 32, BOX.y + 142, name_->keyboard, true, {});
}

void Interface::draw_message(Canvas &canvas, float seconds)
{
	if (message_left_ <= 0)
		return;
	message_left_ -= seconds;
	const float shown = std::min(1.0f, message_left_ * 4), width = std::min(900.0f, Canvas::text_width(Font::TextSemiBold, BODY, message_) + 56);
	const Box box = { 640 - width / 2, 580 + (1 - shown) * 12, width, 52 };
	canvas.fill(box, 0xF3F5F4, shown, 26);
	canvas.text(Font::TextSemiBold, BODY, 640, box.y + 26, 0x0D100F, message_, Align::Center, width - 40);
}

} // namespace x360
