// SPDX-License-Identifier: GPL-3.0-or-later
// The Settings tab: its sections, and the general, language, network and system ones.
#include <iterator>
#include <type_traits>

#include "core/clock.h"
#include "core/navigation.h"
#include "pad/models.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
void Interface::update_setup(uint16_t pressed, Request &request)
{
	if (section_ == Themes && !themes_asked_)
		themes_asked_ = request.list_themes = true;
	if (!inside_) {
		if (pressed & BUTTON_B)
			return go_to(Home);
		section_ = static_cast<Section>(move_along(section_, SECTION_COUNT, pressed));
		if (pressed & (BUTTON_A | BUTTON_RIGHT) && section_ != System && section_ != Credits) {
			inside_ = true;
			enter_look();
			enter_themes();
			request.list_themes = section_ == Themes;
			return;
		}
	}
	if (section_ == Controllers && !inside_ && pressed & BUTTON_Y && can_map()) {
		if (mappable_.size() == 1)
			return open_pad_sheet(mappable_[0]);
		Sheet sheet;
		sheet.title = texts_.get("pad_map");
		for (const int place : mappable_)
			sheet.items.push_back({ std::string(pad_name(controllers_->pads[place].model)), false, [this, place](Request &) { open_pad_sheet(place); } });
		return open_sheet(std::move(sheet));
	}
	if (section_ == System && pressed & BUTTON_X) {
		request.check_memory = true;
		return;
	}
	if (section_ == System && pressed & BUTTON_Y) {
		const auto usb = std::find_if(drives_.begin(), drives_.end(), [](const Drive &drive) { return drive.kind == Drive::Usb && !drive.unreadable; });
		return usb == drives_.end() ? say("events_no_usb") : void(request.save_events = usb->root);
	}
	if (section_ == System && pressed & BUTTON_A) {
		if (update_.state == UpdateStatus::Available)
			ask(texts_.get("update_title", { update_.version }), texts_.get("update_note"), texts_.get("update_now"), [](Request &r) { r.install_update = true; });
		else
			request.check_update = true;
		return;
	}
	if (!inside_)
		return;
	if (pressed & BUTTON_B) {
		inside_ = false;
		return;
	}
	switch (section_) {
	case Look: return update_look(pressed, request);
	case Themes: return update_themes(pressed, request);
	case Tongue:
		language_line_ = move_along(language_line_, languages_.size(), pressed);
		if (pressed & BUTTON_LEFT)
			inside_ = false;
		if (pressed & BUTTON_A) {
			choose_language(language_line_);
			request.save_settings = true;
		}
		break;
	case General: return update_general(pressed, request);
	case News: return update_news(pressed);
	case Network:
		network_line_ = move_along(network_line_, settings_.ftp ? 3 : 1, pressed);
		if (pressed & BUTTON_LEFT)
			inside_ = false;
		if (pressed & BUTTON_A && network_line_ == 0) {
			settings_.ftp = !settings_.ftp;
			request.save_settings = true;
		} else if (pressed & BUTTON_A && network_line_ == 2) {
			settings_.assistants = !settings_.assistants;
			request.save_settings = true;
		} else if (pressed & BUTTON_A) {
			ask(texts_.get("ftp_change"), texts_.get("ftp_change_note"), texts_.get("ftp_change"),
				[](Request &r) { r.new_password = true; });
		}
		break;
	default: break;
	}
}

void Interface::choose_language(size_t index)
{
	settings_.language = languages_[index].code;
	texts_ = Texts(languages_[0].texts, languages_[index].texts);
	list_plugin_apps();
	list_notes();
}

void Interface::draw_setup(Canvas &canvas, const Status &status)
{
	const char *const NAMES[SECTION_COUNT] = { "settings_controllers", "settings_look", "settings_themes", "settings_language", "settings_general", "settings_network", "settings_system", "settings_credits", "settings_news" };
	for (int i = 0; i < SECTION_COUNT; i++) {
		const Box row = { LEFT, 116 + static_cast<float>(i) * 56.5f, 260, 52 };
		const bool here = i == section_, lit = here && !inside_ && !covered();
		if (here)
			canvas.fill(row, lit ? theme_.accent : raised(), 1, small_radius());
		canvas.text(Font::TextSemiBold, 22, row.x + 18, row.y + 26, lit ? text_color_on(theme_.accent) : INK, texts_.get(NAMES[i]), Align::Left, 224);
	}
	const Box pane = { PANE, 116, PANE_WIDTH, 504 };
	canvas.shadow(pane, radius(), theme_.shadow);
	canvas.fill(pane, theme_.surface, 1, radius());
	if (testing()) {
		halo(canvas, pane, theme_.accent);
	}
	switch (section_) {
	case Controllers: draw_controllers(canvas, status); break;
	case Look: draw_look(canvas); break;
	case Themes: draw_themes(canvas, seconds_); break;
	case Tongue: draw_language(canvas); break;
	case General: draw_general(canvas); break;
	case Credits: draw_credits(canvas); break;
	case News: draw_news(canvas, seconds_); break;
	case Network: draw_network(canvas, status); break;
	default: draw_system(canvas, status); break;
	}
}

bool Interface::testing() const { return tab_ == Setup && section_ == Controllers && inside_; }

void Interface::draw_language(Canvas &canvas) const
{
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 161, INK, texts_.get("settings_language"));
	canvas.text(Font::Text, 19, INSIDE, 198, DIM, texts_.get("language_note"));
	const std::string &now = settings_.language.empty() ? console_language_ : settings_.language;
	for (size_t i = 0; i < languages_.size(); i++) {
		const Box row = { INSIDE, 241 + static_cast<float>(i) * 62, 560, 56 };
		const bool here = inside_ && language_line_ == i && !covered();
		const uint32_t ink = here ? text_color_on(theme_.accent) : INK;
		if (here || (!inside_ && languages_[i].code == now))
			canvas.fill(row, here ? theme_.accent : raised(), 1, small_radius());
		const auto name = languages_[i].texts.find("language_name");
		canvas.text(Font::TextSemiBold, 21, row.x + 18, row.y + 28, ink, name == languages_[i].texts.end() ? languages_[i].code : name->second);
		if (languages_[i].code == now)
			canvas.path_outline(ICON_CHECK, { row.x + row.w - 46, row.y + 16, 1, 1 }, ink, 3);
	}
	canvas.text(Font::Text, 18, INSIDE, 582, DIM, texts_.get("language_more"), Align::Left, INSIDE_WIDTH);
}

namespace {

// What the launcher does by itself. Each line's name and what it does, and the switch it turns; the last ones open something.
struct GeneralLine {
	const char *name, *note;
	bool Settings::*on;
};
constexpr GeneralLine GENERAL[] = {
	{ "option_update_check", "note_update_check", &Settings::check_updates },
	{ "option_auto_update", "note_auto_update", &Settings::auto_update },
	{ "option_set_clock", "note_set_clock", &Settings::set_clock },
	{ "option_hide_private", "note_hide_private", &Settings::hide_private },
	{ "option_time_zone", "note_time_zone", nullptr },
	{ "option_covers", "note_covers", nullptr },
	{ "option_servers", "note_server", nullptr },
};
constexpr size_t SERVER_LINE = std::size(GENERAL) - 1, COVERS_LINE = SERVER_LINE - 1;

} // namespace

void Interface::update_general(uint16_t pressed, Request &request)
{
	if (!covers_tried_ && !settings_.covers.empty())
		covers_tried_ = request.try_covers = true;
	general_line_ = move_along(general_line_, std::size(GENERAL), pressed);
	if (pressed & BUTTON_LEFT)
		inside_ = false;
	if (!(pressed & BUTTON_A))
		return;
	if (bool Settings::*const on = GENERAL[general_line_].on) {
		settings_.*on = !(settings_.*on);
		// What isn't looked for can't be installed.
		if (on == &Settings::check_updates && !settings_.check_updates)
			settings_.auto_update = false;
		else if (on == &Settings::auto_update && settings_.auto_update)
			settings_.check_updates = true;
		request.save_settings = true;
		return;
	}
	if (general_line_ == COVERS_LINE)
		return choose_covers(request);
	if (general_line_ == SERVER_LINE)
		return choose_servers();
	Sheet sheet;
	sheet.title = texts_.get("option_time_zone");
	const auto add = [&](std::string name, int zone) {
		if (zone == settings_.time_zone)
			sheet.selected = sheet.items.size();
		sheet.items.push_back({ std::move(name), false, [this, zone](Request &r) {
			settings_.time_zone = zone;
			r.save_settings = true;
		} });
	};
	add(texts_.get("zone_console"), Settings::CONSOLES_ZONE);
	for (const int zone : time_zones())
		add(time_zone_name(zone), zone);
	open_sheet(std::move(sheet));
}

// Types one: in the place of another, or after the last.
void Interface::ask_covers(size_t at)
{
	const bool another = at >= settings_.covers.size();
	ask_address(texts_.get("covers_add"), [this, at, another](Request &request, const std::string &address) {
		if (another)
			settings_.covers.push_back(address);
		else
			settings_.covers[at] = address;
		request.save_settings = request.look_for_covers = true;
		covers_states_.erase(address);
		choose_covers(request, at);
	}, another ? "" : settings_.covers[at], texts_.get("covers_example"), "https://");
}

Request Interface::add_covers(const std::string &address, const std::string &instead_of)
{
	Request request;
	std::vector<std::string> &covers = settings_.covers;
	const std::string url = covers_url(address);
	const auto old = std::find_if(covers.begin(), covers.end(), [&](const std::string &one) { return !instead_of.empty() && (one == instead_of || shown_url(one) == instead_of); });
	if (url.empty() || (old == covers.end() && !instead_of.empty()))
		return request;
	const bool there = std::find(covers.begin(), covers.end(), url) != covers.end();
	if (old != covers.end() && *old != url && there)
		covers.erase(old);
	else if (old != covers.end())
		*old = url;
	else if (!there && covers.size() < COVERS_ADDRESSES_MAX)
		covers.push_back(url);
	covers_states_.erase(url);
	request.save_settings = request.look_for_covers = true;
	return request;
}

CoversState Interface::covers_state(const std::string &address) const
{
	const auto known = covers_states_.find(address);
	return known == covers_states_.end() ? CoversState::Trying : known->second;
}

uint32_t Interface::state_color(CoversState state) { return state == CoversState::Trying ? INK : state == CoversState::Works ? GOOD : BAD; }

// On a dark circle, so that its color is seen over the accent too.
void Interface::draw_state(Canvas &canvas, float x, float y, CoversState state) const
{
	canvas.circle(x, y, 14, DARK);
	if (state != CoversState::Trying)
		return canvas.path_outline(state == CoversState::Works ? ICON_CHECK : ICON_CROSS, { x - 9.6f, y - 9.6f, 0.8f, 0.8f }, state_color(state), 2.6f);
	for (const float side : { -6.0f, 0.0f, 6.0f })
		canvas.circle(x + side, y, 2, DIM);
}

void Interface::open_covers(size_t at)
{
	Sheet sheet;
	sheet.title = veiled(shown_url(settings_.covers[at]));
	sheet.items.push_back({ texts_.get("covers_change"), false, [this, at](Request &) { ask_covers(at); } });
	if (at)
		sheet.items.push_back({ texts_.get("covers_first"), false, [this, at](Request &r) {
			const auto one = settings_.covers.begin() + static_cast<std::ptrdiff_t>(at);
			std::rotate(settings_.covers.begin(), one, one + 1);
			r.save_settings = r.look_for_covers = true;
		} });
	sheet.items.push_back({ texts_.get("covers_remove"), true, [this, at](Request &r) {
		settings_.covers.erase(settings_.covers.begin() + static_cast<std::ptrdiff_t>(at));
		r.save_settings = r.look_for_covers = true;
	} });
	open_sheet(std::move(sheet));
}

void Interface::choose_covers(Request &request, size_t selected)
{
	if (settings_.covers.empty())
		return ask_covers(0);
	Sheet sheet;
	sheet.title = texts_.get("option_covers");
	for (size_t i = 0; i < settings_.covers.size(); i++)
		sheet.items.push_back({ veiled(shown_url(settings_.covers[i])), false, [this, i](Request &) { open_covers(i); }, settings_.covers[i] });
	if (settings_.covers.size() < COVERS_ADDRESSES_MAX)
		sheet.items.push_back({ texts_.get("covers_another"), false, [this](Request &) { ask_covers(settings_.covers.size()); } });
	sheet.items.push_back({ texts_.get("server_look"), false, [this](Request &r) {
		r.look_for_covers = true;
		covers_states_.clear();
		choose_covers(r, settings_.covers.size() + (settings_.covers.size() < COVERS_ADDRESSES_MAX));
		say("covers_looking");
	} });
	sheet.selected = selected;
	request.try_covers = true;
	open_sheet(std::move(sheet));
}

void Interface::draw_general(Canvas &canvas)
{
	static_assert(std::size(GENERAL) <= std::extent_v<decltype(general_knobs_)>);
	constexpr float FIRST = 188, PITCH = 50;
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 161, INK, texts_.get("general_title"));
	for (size_t i = 0; i < std::size(GENERAL); i++) {
		const GeneralLine &line = GENERAL[i];
		const Box box = { INSIDE, FIRST + static_cast<float>(i) * PITCH, INSIDE_WIDTH, 44 };
		const bool here = inside_ && general_line_ == i, lit = here && !covered();
		canvas.fill(box, lit ? theme_.accent : raised(), here || lit ? 1.0f : 0.55f, small_radius());
		const float middle = box.y + box.h / 2;
		const uint32_t ink = lit ? text_color_on(theme_.accent) : INK;
		canvas.text(Font::TextSemiBold, 21, box.x + 22, middle, ink, texts_.get(line.name), Align::Left, 520);
		if (!line.on) {
			const std::string zone = settings_.time_zone == Settings::CONSOLES_ZONE ? texts_.get("zone_console") : time_zone_name(settings_.time_zone);
			const std::vector<std::string> *const all = i == COVERS_LINE ? &settings_.covers : i == SERVER_LINE ? &settings_.servers : nullptr;
			if (all && !all->empty()) {
				// The worst of them.
				CoversState state = CoversState::Works;
				for (const std::string &one : *all) {
					const GameServer *const server = i == SERVER_LINE ? server_at(one) : nullptr;
					const CoversState its = i == COVERS_LINE ? covers_state(one) : server ? state_of(server->state) : CoversState::Trying;
					if (state == CoversState::Works || its == CoversState::Trying)
						state = its;
				}
				draw_state(canvas, box.x + box.w - 36, middle, state);
				canvas.text(Font::Text, 20, box.x + box.w - 62, middle, lit ? ink : state_color(state), all->size() == 1 ? veiled(shown_url(all->front())) : std::to_string(all->size()), Align::Right, 380);
				continue;
			}
			canvas.text(Font::Text, 20, box.x + box.w - 22, middle, ink, all ? texts_.get("covers_none") : zone, Align::Right, 420);
			continue;
		}
		const Box track = { box.x + box.w - 78, middle - 16, 56, 32 };
		toggle(canvas, track, settings_.*line.on, lit, general_knobs_[i]);
	}
	canvas.paragraph(Font::Text, 19, INSIDE, 550, DIM, texts_.get(GENERAL[general_line_].note), INSIDE_WIDTH, 2);
}

void Interface::draw_network(Canvas &canvas, const Status &status)
{
	const bool on = settings_.ftp;
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 161, INK, texts_.get("ftp_title"));
	canvas.text(Font::Text, 19, INSIDE, 198, DIM, texts_.get(on ? "ftp_on_note" : "ftp_off_note"), Align::Left, INSIDE_WIDTH);
	const Box box = { INSIDE, 241, INSIDE_WIDTH, 99 };
	canvas.fill(box, raised(), 1, radius());
	if (inside_ && network_line_ == 0)
		focus(canvas, box);
	canvas.text(Font::DisplayBold, 24, box.x + 24, box.y + 35, INK, texts_.get("ftp_server"));
	canvas.text(Font::Text, 18, box.x + 24, box.y + 65, DIM, texts_.get(on ? "ftp_on" : "ftp_off"));
	const Box track = { box.x + box.w - 100, box.y + 28, 76, 42 };
	toggle(canvas, track, on, false, ftp_knob_);
	if (!on)
		return;
	canvas.text(Font::DisplayExtraBold, 38, INSIDE, 389, INK, status.ftp_address.empty() ? texts_.get("ftp_waiting") : "ftp://" + veiled(status.ftp_address));
	const auto row = [&](float y, const char *key, const std::string &value, bool here) {
		const Box line = { INSIDE, y - 27, INSIDE_WIDTH, 54 };
		if (here)
			canvas.fill(line, covered() ? raised() : theme_.accent, 1, small_radius());
		const uint32_t ink = here && !covered() ? text_color_on(theme_.accent) : INK;
		canvas.text(Font::Text, 20, line.x + 24, y, ink, texts_.get(key));
		canvas.text(Font::TextSemiBold, 20, line.x + line.w - 24, y, ink, value, Align::Right);
	};
	row(454, "ftp_user", status.ftp_user, false);
	row(511, "ftp_password", veiled(status.ftp_password), inside_ && network_line_ == 1);
	row(568, "assistants", texts_.get(settings_.assistants ? "assistants_on" : "assistants_off"), inside_ && network_line_ == 2);
}

std::string Interface::version_text(const std::string &running) const
{
	constexpr const char *ERRORS[] = { "", "update_no_network", "update_bad_clock", "update_untrusted", "update_not_saved" };
	switch (update_.state) {
	case UpdateStatus::Checking: return texts_.get("system_version", { running }) + ". " + texts_.get("update_looking");
	case UpdateStatus::Current: return texts_.get("system_up_to_date", { running });
	case UpdateStatus::Available: return texts_.get("system_update_available", { running, update_.version });
	case UpdateStatus::Downloading: return texts_.get("update_downloading", { update_.version, std::to_string(update_.percent) });
	case UpdateStatus::Installed: return texts_.get(settings_.auto_update ? "update_next_time" : "update_opening", { update_.version });
	case UpdateStatus::Failed: return texts_.get(ERRORS[update_.error]);
	default: return texts_.get("system_version", { running });
	}
}

void Interface::draw_system(Canvas &canvas, const Status &status) const
{
	const bool bad = status.bad_memory;
	if (bad) {
		const Box box = { INSIDE, 144, INSIDE_WIDTH, 118 };
		canvas.fill(box, 0x4A1F1C, 1, radius());
		canvas.path_outline(ICON_WARNING, { box.x + 22, box.y + 20, 1.6f, 1.6f }, 0xFFB4A8, 2.6f);
		canvas.text(Font::DisplayExtraBold, 25, box.x + 82, box.y + 32, 0xFFE9E5, texts_.get("memory_bad"), Align::Left, box.w - 106);
		canvas.paragraph(Font::Text, 17, box.x + 82, box.y + 64, 0xFFCFC7, texts_.get("memory_bad_note"), box.w - 106, 2);
	} else {
		canvas.text(Font::DisplayExtraBold, 30, INSIDE, 161, INK, texts_.get("system_good"));
	}
	const float heat = bad ? 310 : 236, meters = bad ? 402 : 347, pitch = bad ? 66 : 79;
	if (status.heat) {
		const std::pair<const char *, float> HEAT[] = { { "system_cpu", status.heat->cpu }, { "system_gpu", status.heat->gpu },
			{ "system_memory", status.heat->memory } };
		for (size_t i = 0; i < 3; i++) {
			const float x = INSIDE + static_cast<float>(i) * 273;
			canvas.text(Font::DisplayExtraBold, 56, x, heat, INK, degrees(HEAT[i].second));
			canvas.text(Font::Text, 19, x, heat + 45, DIM, texts_.get(HEAT[i].first));
		}
	}
	struct Meter {
		std::string name, text;
		float share;
		bool bad = false;
	};
	std::vector<Meter> list;
	if (status.memory_total) {
		const std::string total = std::to_string(status.memory_total >> 20), used = std::to_string(status.memory_used >> 20);
		list.push_back({ texts_.get("system_ram"), texts_.get("system_used", { used, total }),
			static_cast<float>(status.memory_used) / static_cast<float>(status.memory_total) });
	}
	for (const Drive &drive : drives_) {
		if (drive.kind > Drive::External || !drive.total_bytes)
			continue;
		const bool failing = bad && drive.kind == Drive::Internal;
		list.push_back({ drive_name(drive), failing ? texts_.get("memory_bad_short") : texts_.get("system_free", { bytes_text(drive.free_bytes), bytes_text(drive.total_bytes) }),
			failing ? 1 : 1 - static_cast<float>(drive.free_bytes) / static_cast<float>(drive.total_bytes), failing });
	}
	for (size_t i = 0; i < std::min<size_t>(list.size(), 4); i++) {
		const float x = INSIDE + static_cast<float>(i % 2) * 418, y = meters + static_cast<float>(i / 2) * pitch;
		const float width = i % 2 == 0 && i + 1 == list.size() ? INSIDE_WIDTH : 378;
		canvas.text(Font::TextSemiBold, 19, x, y, INK, list[i].name);
		canvas.text(Font::Text, 18, x + width, y, DIM, list[i].text, Align::Right);
		// Yellow warns that it's filling up.
		meter(canvas, { x, y + 20, width, 12 }, list[i].share, list[i].bad ? WARM : list[i].share >= 0.9f ? STAR : theme_.accent);
	}
	canvas.text(Font::Text, 20, INSIDE, 578, INK, version_text(status.version));
	if (status.checking_memory)
		canvas.text(Font::Text, 20, RIGHT - 32, 578, DIM, texts_.get("system_checking"), Align::Right);
}

} // namespace x360
