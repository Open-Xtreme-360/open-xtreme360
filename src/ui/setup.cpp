// SPDX-License-Identifier: GPL-3.0-or-later
// The Settings tab: its sections, and the general, language, network and system ones.
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <numbers>
#include <span>
#include <type_traits>

#include "core/clock.h"
#include "core/navigation.h"
#include "pad/models.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

// A color part of the way from one to another.
uint32_t between(uint32_t from, uint32_t to, float part)
{
	uint32_t color = 0;
	for (const int shift : { 16, 8, 0 }) {
		const auto a = static_cast<float>(from >> shift & 0xFF), b = static_cast<float>(to >> shift & 0xFF);
		color |= static_cast<uint32_t>(std::lround(a + (b - a) * part)) << shift;
	}
	return color;
}

} // namespace

void Interface::update_setup(uint16_t pressed, Request &request)
{
	// Each time it's gone to, as the network may not have been there before.
	request.author_picture = section_ == Credits && !about_shown_;
	about_shown_ = section_ == Credits;
	if (!inside_) {
		if (pressed & BUTTON_B)
			return go_to(Home);
		section_ = static_cast<Section>(move_along(section_, SECTION_COUNT, pressed));
		if (pressed & (BUTTON_A | BUTTON_RIGHT) && section_ < System) {
			inside_ = true;
			enter_look();
			request.list_themes = section_ == Look;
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
	case Tongue:
		language_line_ = move_along(language_line_, languages_.size(), pressed);
		if (pressed & BUTTON_LEFT)
			inside_ = false;
		if (pressed & BUTTON_A) {
			choose_language(language_line_);
			request.save_settings = true;
		}
		break;
	case Access: return update_access(pressed, request);
	case Kids: return update_kids(pressed, request);
	case General: return update_general(pressed, request);
	case Network:
		// Without FTP there are only it and the saves, which are last either way.
		network_line_ = move_along(settings_.ftp ? network_line_ : std::min<size_t>(network_line_, 1), settings_.ftp ? 4 : 2, pressed);
		if (pressed & BUTTON_LEFT)
			inside_ = false;
		if (pressed & BUTTON_A && network_line_ == 0) {
			settings_.ftp = !settings_.ftp;
			request.save_settings = true;
		} else if (pressed & BUTTON_A && network_line_ == (settings_.ftp ? 3 : 1)) {
			settings_.save_backup = !settings_.save_backup;
			request.save_settings = true;
			request.back_up_saves = settings_.save_backup;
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
	const char *const NAMES[SECTION_COUNT] = { "settings_controllers", "settings_look", "settings_access", "settings_language", "settings_general", "settings_kids", "settings_network", "settings_system", "settings_credits", "settings_news" };
	for (int i = 0; i < SECTION_COUNT; i++) {
		constexpr float PITCH = 504.0f / static_cast<float>(SECTION_COUNT);
		const Box row = { LEFT, 116 + static_cast<float>(i) * PITCH, 260, PITCH - 5 };
		const bool here = i == section_, lit = here && !inside_ && !covered();
		if (here)
			canvas.fill(row, lit ? theme_.accent : raised(), 1, small_radius());
		canvas.text(Font::TextSemiBold, BODY, row.x + 18, row.y + row.h / 2, lit ? text_color_on(theme_.accent) : INK, texts_.get(NAMES[i]), Align::Left, 224);
	}
	const Box pane = { PANE, 116, PANE_WIDTH, 504 };
	canvas.fill(pane, theme_.surface, 1, radius());
	switch (section_) {
	case Controllers: draw_controllers(canvas, status); break;
	case Look: draw_look(canvas, seconds_); break;
	case Tongue: draw_language(canvas); break;
	case Access: draw_access(canvas); break;
	case Kids: draw_kids(canvas); break;
	case General: draw_general(canvas); break;
	case Credits: draw_credits(canvas, status); break;
	case News: draw_news(canvas); break;
	case Network: draw_network(canvas, status); break;
	default: draw_system(canvas, status); break;
	}
}

bool Interface::testing() const { return tab_ == Setup && section_ == Controllers && inside_; }

void Interface::draw_language(Canvas &canvas) const
{
	const std::string &now = settings_.language.empty() ? console_language_ : settings_.language;
	for (size_t i = 0; i < languages_.size(); i++) {
		const Box row = { INSIDE, 140 + static_cast<float>(i) * 62, INSIDE_WIDTH, 56 };
		const bool here = inside_ && language_line_ == i && !covered();
		const uint32_t ink = here ? text_color_on(theme_.accent) : INK;
		if (here || (!inside_ && languages_[i].code == now))
			canvas.fill(row, here ? theme_.accent : raised(), 1, small_radius());
		const auto name = languages_[i].texts.find("language_name");
		canvas.text(Font::TextSemiBold, BODY, row.x + 18, row.y + 28, ink, name == languages_[i].texts.end() ? languages_[i].code : name->second);
		if (languages_[i].code == now)
			canvas.path_outline(ICON_CHECK, { row.x + row.w - 46, row.y + 16, 1, 1 }, ink, 3);
	}
	canvas.text(Font::Text, NOTE, INSIDE, 582, DIM, texts_.get("language_more"), Align::Left, INSIDE_WIDTH);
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
	{ "option_sounds", "note_sounds", nullptr },
	{ "fan", "note_fan", nullptr },
	{ "option_time_zone", "note_time_zone", nullptr },
	{ "option_covers", "note_covers", nullptr },
	{ "option_servers", "note_server", nullptr },
};
constexpr size_t SERVER_LINE = std::size(GENERAL) - 1, COVERS_LINE = SERVER_LINE - 1, FAN_LINE = COVERS_LINE - 2, SOUNDS_LINE = FAN_LINE - 1;

} // namespace

void Interface::update_general(uint16_t pressed, Request &request)
{
	if (!covers_tried_ && !settings_.covers.empty())
		covers_tried_ = request.try_covers = true;
	general_line_ = move_along(general_line_, std::size(GENERAL), pressed);
	if (general_line_ == FAN_LINE && pressed & (BUTTON_A | BUTTON_RIGHT | (settings_.fan ? BUTTON_LEFT : 0)))
		return update_fan(pressed, request);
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
	if (general_line_ == SOUNDS_LINE) {
		settings_.sounds = static_cast<SoundStyle>((static_cast<int>(settings_.sounds) + 1) % SOUND_STYLES);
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

// A text that's too long for its place goes by, over and over.
void Interface::draw_passing(Canvas &canvas, const Box &place, uint32_t color, const PassingText &text) const
{
	constexpr float SPEED = 45;
	if (still) {
		canvas.text(Font::Text, BODY, place.x, place.y + place.h / 2, color, text.text, Align::Left, place.w);
		return;
	}
	canvas.clip(place);
	for (float x = place.x - std::fmod(passing_ * SPEED, text.width); x < place.x + place.w; x += text.width)
		canvas.text(Font::Text, BODY, x, place.y + place.h / 2, color, text.text);
	canvas.unclip();
}

void Interface::draw_general(Canvas &canvas)
{
	constexpr float HOUR = 3600;
	passing_ = std::fmod(passing_ + seconds_, HOUR);
	static_assert(std::size(GENERAL) <= std::extent_v<decltype(general_knobs_)>);
	constexpr float FIRST = 129, PITCH = 47;
	for (size_t i = 0; i < std::size(GENERAL); i++) {
		const GeneralLine &line = GENERAL[i];
		const Box box = { INSIDE, FIRST + static_cast<float>(i) * PITCH, INSIDE_WIDTH, 44 };
		const bool here = inside_ && general_line_ == i, lit = here && !covered();
		if (here)
			canvas.fill(box, lit ? theme_.accent : raised(), 1, small_radius());
		const float middle = box.y + box.h / 2;
		const uint32_t ink = lit ? text_color_on(theme_.accent) : INK;
		canvas.text(Font::TextSemiBold, BODY, box.x + 22, middle, ink, texts_.get(line.name), Align::Left, 520);
		if (i == FAN_LINE) {
			draw_fan(canvas, { box.x + 260, box.y, box.w - 282, box.h }, lit, general_knobs_[i]);
			continue;
		}
		if (i == SOUNDS_LINE) {
			constexpr const char *STYLES[] = { "sounds_off", "sounds_soft", "sounds_tactile", "sounds_deep" };
			canvas.text(Font::Text, BODY, box.x + box.w - 22, middle, ink, texts_.get(STYLES[static_cast<int>(settings_.sounds)]), Align::Right, 300);
			continue;
		}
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
				constexpr float ROOM = 380;
				PassingText &urls = passing_texts_[i == SERVER_LINE];
				if (urls.of != *all || urls.veiled != settings_.hide_private) {
					urls = { *all, settings_.hide_private, "", 0 };
					for (const std::string &one : *all)
						urls.text += veiled(shown_url(one)) + ", ";
					urls.width = Canvas::text_width(Font::Text, BODY, urls.text);
				}
				const Box place = { box.x + box.w - 62 - ROOM, box.y, ROOM, box.h };
				const std::string_view text = std::string_view(urls.text).substr(0, urls.text.size() - 2);
				if (urls.width <= ROOM)
					canvas.text(Font::Text, BODY, place.x + ROOM, middle, lit ? ink : state_color(state), text, Align::Right, ROOM);
				else
					draw_passing(canvas, place, lit ? ink : state_color(state), urls);
				continue;
			}
			canvas.text(Font::Text, BODY, box.x + box.w - 22, middle, ink, all ? texts_.get("covers_none") : zone, Align::Right, 420);
			continue;
		}
		const Box track = { box.x + box.w - 78, middle - 16, 56, 32 };
		toggle(canvas, track, settings_.*line.on, lit, general_knobs_[i]);
	}
	canvas.paragraph(Font::Text, BODY, INSIDE + 22, 572, DIM, texts_.get(GENERAL[general_line_].note, { std::to_string(FAN_IN_GAMES) }), INSIDE_WIDTH - 44, 2);
}

namespace {

struct AccessLine {
	const char *name;
	bool Settings::*on;
};
constexpr AccessLine ACCESS[] = {
	{ "access_large", &Settings::large_text },
	{ "access_contrast", &Settings::high_contrast },
	{ "access_still", &Settings::less_motion },
	{ "access_colors", &Settings::safe_colors },
};

} // namespace

void Interface::update_access(uint16_t pressed, Request &request)
{
	access_line_ = move_along(access_line_, std::size(ACCESS), pressed);
	if (pressed & BUTTON_LEFT)
		inside_ = false;
	if (!(pressed & BUTTON_A))
		return;
	bool &on = settings_.*ACCESS[access_line_].on;
	on = !on;
	request.save_settings = true;
}

void Interface::draw_access(Canvas &canvas)
{
	static_assert(std::size(ACCESS) == std::extent_v<decltype(access_knobs_)>);
	constexpr float FIRST = 129, PITCH = 47; // as the general ones
	for (size_t i = 0; i < std::size(ACCESS); i++) {
		const Box box = { INSIDE, FIRST + static_cast<float>(i) * PITCH, INSIDE_WIDTH, 44 };
		const bool here = inside_ && access_line_ == i, lit = here && !covered();
		if (here)
			canvas.fill(box, lit ? theme_.accent : raised(), 1, small_radius());
		const float middle = box.y + box.h / 2;
		canvas.text(Font::TextSemiBold, BODY, box.x + 22, middle, lit ? text_color_on(theme_.accent) : INK, texts_.get(ACCESS[i].name), Align::Left, 520);
		toggle(canvas, { box.x + box.w - 78, middle - 16, 56, 32 }, settings_.*ACCESS[i].on, lit, access_knobs_[i]);
	}
}

void Interface::draw_network(Canvas &canvas, const Status &status)
{
	constexpr int NOT_A_LINE = -1;
	const bool on = settings_.ftp;
	const auto row = [&](float y, int line, const char *key, uint32_t color = INK) {
		const Box box = { INSIDE, y, INSIDE_WIDTH, 50 };
		const bool here = inside_ && static_cast<int>(network_line_) == line, lit = here && !covered();
		if (here)
			canvas.fill(box, lit ? theme_.accent : raised(), 1, small_radius());
		canvas.text(Font::TextSemiBold, BODY, box.x + 22, y + 25, lit ? text_color_on(theme_.accent) : color, texts_.get(key));
		return lit;
	};
	const auto value = [&](float y, bool lit, const std::string &text) {
		canvas.text(Font::Text, BODY, INSIDE + INSIDE_WIDTH - 22, y + 25, lit ? text_color_on(theme_.accent) : DIM, text, Align::Right);
	};
	const auto track = [](float y) { return Box{ INSIDE + INSIDE_WIDTH - 78, y + 9, 56, 32 }; };
	constexpr float FTP = 138;
	const bool ftp_lit = row(FTP, 0, "ftp_server");
	toggle(canvas, track(FTP), on, ftp_lit, ftp_knob_);
	canvas.text(Font::Text, NOTE, INSIDE + 22, FTP + 72, DIM, texts_.get(on ? "ftp_on_note" : "ftp_off_note"), Align::Left, INSIDE_WIDTH - 44);
	const float assistants = on ? 456 : 264;
	if (on) {
		canvas.text(Font::DisplayExtraBold, TITLE, INSIDE + 22, 260, INK, status.ftp_address.empty() ? texts_.get("ftp_waiting") : "ftp://" + veiled(status.ftp_address));
		value(298, row(298, NOT_A_LINE, "ftp_user"), status.ftp_user);
		value(355, row(355, 1, "ftp_password"), veiled(status.ftp_password));
		const bool lit = row(assistants, 2, "assistants");
		toggle(canvas, track(assistants), settings_.assistants, lit, assistants_knob_);
	} else {
		// They come over FTP.
		row(assistants, NOT_A_LINE, "assistants", DIM);
		value(assistants, false, texts_.get("assistants_need_ftp"));
	}
	const float saves = assistants + 57;
	const bool lit = row(saves, on ? 3 : 1, "saves_backup");
	toggle(canvas, track(saves), settings_.save_backup, lit, saves_knob_);
	if (settings_.save_backup)
		canvas.text(Font::Text, BODY, INSIDE + INSIDE_WIDTH - 94, saves + 25, lit ? text_color_on(theme_.accent) : saves_taken_ && !saves_.problem ? DIM : WARM, saves_text(), Align::Right, 400);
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

// A sample each some seconds, whatever is on the screen, so that the graphs have something to tell.
void Interface::follow_console(const Status &status, float seconds)
{
	if (!status.heat && !status.memory_total)
		return;
	sample_part_ += seconds / SAMPLE_SECONDS;
	if (sample_count_ && sample_part_ < 1)
		return;
	sample_part_ = 0;
	const Heat heat = status.heat.value_or(Heat{});
	samples_[sample_next_] = { heat.cpu, heat.gpu, heat.memory, status.memory_total ? 100 * static_cast<float>(status.memory_used) / static_cast<float>(status.memory_total) : 0 };
	sample_next_ = (sample_next_ + 1) % SAMPLES;
	sample_count_ = std::min(sample_count_ + 1, SAMPLES);
}

// The temperatures of the last minutes, all on one graph as they're close to each other, and what each is now over it.
void Interface::draw_heat(Canvas &canvas, const Box &box, const Heat &heat) const
{
	constexpr float PAD = 18, SCALE = 40, WARNS = 80, TOO_HOT = 90, TENS = 10, POINT = 5;
	constexpr size_t APART = 15; // samples from one upright line to the next
	struct Part {
		const char *name;
		float now;
		uint32_t color;
	};
	const Part parts[] = { { "system_cpu", heat.cpu, CPU_COLOR }, { "system_gpu", heat.gpu, GPU_COLOR }, { "system_memory", heat.memory, MEMORY_COLOR } };
	canvas.fill(box, raised(), 1, radius());
	const float middle = box.y + 28;
	float x = box.x + PAD;
	for (const auto &[name, now, color] : parts) {
		canvas.circle(x + 6, middle, 6, color);
		x += 22 + canvas.text(Font::Text, BODY, x + 22, middle, DIM, texts_.get(name)) + 10;
		x += canvas.text(Font::DisplayExtraBold, HEAD, x, middle, now >= TOO_HOT ? WARM : now >= WARNS ? STAR : INK, degrees(now)) + 36;
	}

	const auto ago = [&](size_t which, size_t samples) { return samples_[(sample_next_ + 2 * SAMPLES - 1 - std::min(samples, std::max<size_t>(sample_count_, 1) - 1)) % SAMPLES][which]; };
	float low = std::min({ heat.cpu, heat.gpu, heat.memory }), high = std::max({ heat.cpu, heat.gpu, heat.memory });
	for (size_t i = 0; i < sample_count_ * std::size(parts); i++) {
		const float one = ago(i % std::size(parts), i / std::size(parts));
		low = std::min(low, one), high = std::max(high, one);
	}
	// In whole tens, with some room, so that it seldom changes.
	low = std::floor((low - 2) / TENS) * TENS;
	high = std::ceil((high + 2) / TENS) * TENS;
	const Box graph = { box.x + PAD + SCALE, box.y + 56, box.w - 2 * PAD - SCALE, box.h - 56 - PAD };
	const auto height = [&](float degree) { return graph.y + graph.h * (1 - (degree - low) / (high - low)); };
	canvas.fill(graph, DARK, 0.3f, 6);
	for (float degree = low; degree <= high; degree += TENS) {
		canvas.fill({ graph.x, height(degree) - 0.5f, graph.w, 1 }, EDGE, 0.25f);
		canvas.text(Font::Text, CAP, graph.x - 10, height(degree), DIM, degrees(degree), Align::Right);
	}
	// It all slides as the time goes by. The newest is still past the edge.
	const float width = graph.w - POINT - 4, step = width / static_cast<float>(SAMPLES - 2), part = std::min(sample_part_, 1.0f), right = graph.x + width;
	canvas.clip({ graph.x, graph.y - 3, width, graph.h + 3 });
	for (size_t i = (sample_next_ + SAMPLES - 1) % APART; i <= SAMPLES; i += APART)
		canvas.fill({ right - step * (static_cast<float>(i) + part - 1), graph.y, 1, graph.h }, EDGE, 0.15f);
	std::array<ImVec2, SAMPLES> points;
	float ends[std::size(parts)] = {};
	for (size_t which = 0; which < std::size(parts); which++) {
		for (size_t i = 0; i < sample_count_; i++) {
			// Each with a part of those beside it, for a curve rather than steps.
			const float degree = (ago(which, i ? i - 1 : 0) + 2 * ago(which, i) + ago(which, i + 1)) / 4;
			points[i] = { right - step * (static_cast<float>(i) + part - 1), height(degree) };
		}
		canvas.area(std::span(points.data(), sample_count_), graph.y + graph.h, parts[which].color, 3, 0.2f);
		ends[which] = sample_count_ > 1 ? points[1].y + (points[0].y - points[1].y) * part : height(parts[which].now);
	}
	canvas.unclip();
	for (size_t which = 0; which < std::size(parts); which++) {
		canvas.circle(right, ends[which], POINT + 2, raised());
		canvas.circle(right, ends[which], POINT, parts[which].color);
	}
}

// A slider that goes from green to red, with the switches' knob. At its start the console looks after the fan.
void Interface::draw_fan(Canvas &canvas, const Box &box, bool lit, Elastic &knob) const
{
	constexpr float VALUE = 118, WIDTH = 220, HEIGHT = 8, KNOB = 20;
	constexpr int STEPS = (FAN_MOST - FAN_LEAST) / FAN_STEP + 1;
	const uint32_t ink = lit ? text_color_on(theme_.accent) : INK;
	const float middle = box.y + box.h / 2;
	canvas.text(Font::Text, BODY, box.x + box.w, middle, ink, settings_.fan ? std::to_string(settings_.fan) + "%" : texts_.get("fan_automatic"), Align::Right, VALUE - 12);
	const Box bar = { box.x + box.w - VALUE - WIDTH, middle - HEIGHT / 2, WIDTH, HEIGHT };
	const int step = settings_.fan ? (settings_.fan - FAN_LEAST) / FAN_STEP + 1 : 0;
	const float across = bar.w - KNOB, edge = HEIGHT / 2;
	const Box now = knob.follow({ across * static_cast<float>(step) / STEPS, 0, KNOB, KNOB }, 0, frame_, seconds_);
	const float reach = std::clamp(now.x + now.w / 2, edge, bar.w - edge), half = bar.w / 2;
	canvas.fill(bar, lit ? ink : track(0), lit ? 0.35f : 1, round(edge));
	if (now.x > 1) {
		const auto color = [&](float x) { return x < half ? between(GOOD, STAR, x / half) : between(STAR, BAD, x / half - 1); };
		canvas.fill({ bar.x, bar.y, HEIGHT, HEIGHT }, GOOD, 1, round(edge));
		canvas.across({ bar.x + edge, bar.y, std::min(reach, half) - edge, HEIGHT }, color(edge), color(std::min(reach, half)));
		if (reach > half)
			canvas.across({ bar.x + half, bar.y, reach - half, HEIGHT }, STAR, color(reach));
	}
	canvas.fill({ bar.x + now.x, middle - now.h / 2, now.w, now.h }, step || lit ? ink : EDGE, 1, round(KNOB / 2));
}

// A goes around them all.
void Interface::update_fan(uint16_t pressed, Request &request)
{
	const int before = settings_.fan;
	if (pressed & BUTTON_LEFT)
		settings_.fan = settings_.fan <= FAN_LEAST ? 0 : settings_.fan - FAN_STEP;
	else if (settings_.fan < FAN_MOST)
		settings_.fan = settings_.fan ? settings_.fan + FAN_STEP : FAN_LEAST;
	else if (pressed & BUTTON_A)
		settings_.fan = 0;
	request.save_settings = settings_.fan != before;
}

// The memory in use, drawn as the drives are.
void Interface::draw_memory(Canvas &canvas, const Box &box, uint64_t used, uint64_t total) const
{
	const float share = std::clamp(static_cast<float>(used) / static_cast<float>(total), 0.0f, 1.0f);
	const bool full = box.h >= 90;
	const float middle = box.y + 15;
	canvas.text(Font::TextSemiBold, BODY, box.x, middle, INK, "RAM");
	canvas.text(Font::DisplayBold, BODY, box.x + box.w, middle, INK, std::to_string(used >> 20) + " MB", Align::Right);
	const Box bar = { box.x, box.y + 34, box.w, box.h - (full ? 66 : 40) };
	canvas.fill(bar, DARK, 0.35f, small_radius());
	canvas.fill({ bar.x, bar.y, std::max(6.0f, bar.w * share), bar.h }, RAM_VIOLET, 1, small_radius(), share < 1 ? ImDrawFlags_RoundCornersLeft : 0);
	if (full)
		canvas.text(Font::Text, NOTE, box.x + box.w, bar.y + bar.h + 16, DIM, texts_.get("files_free", { std::to_string((total - std::min(used, total)) >> 20) + " MB" }), Align::Right);
}

// A drive as one bar, with what takes it in blocks. Without room for what each is, only what's left is said.
void Interface::draw_drive(Canvas &canvas, const Box &box, const Drive &drive, bool failing) const
{
	const bool full = box.h >= 90 && !failing, one_line = box.h < 50;
	const float middle = one_line ? box.y + box.h / 2 : box.y + 15;
	const std::string text = failing ? texts_.get("memory_bad_short") : full ? bytes_text(drive.total_bytes) : free_text(drive);
	const float said = canvas.text(Font::Text, NOTE, box.x + box.w, middle, failing ? WARM : DIM, text, Align::Right);
	const float name = canvas.text(Font::TextSemiBold, BODY, box.x, middle, INK, drive_name(drive), Align::Left, one_line ? 90 : box.w - said - 12);
	if (drive.kind == Drive::HardDrive && drive_health_) {
		// A shape for each too, not only a color.
		const DriveHealth &health = *drive_health_;
		const bool good = health.state == DriveHealth::Good;
		const float x = box.x + name + 14;
		if (good)
			canvas.circle(x + 5, middle, 5, GOOD);
		else
			canvas.path_outline(ICON_WARNING, { x - 2, middle - 8, 0.65f, 0.65f }, health.state == DriveHealth::Worn ? STAR : WARM, 2);
		if (const float room = box.w - said - name - 50; !one_line && room > 60) {
			std::string state = texts_.get(good ? "hdd_good" : health.state == DriveHealth::Worn ? "hdd_worn" : "hdd_bad", { std::to_string(health.moved_sectors + health.unreadable_sectors) });
			if (health.degrees)
				state += " · " + degrees(static_cast<float>(*health.degrees));
			canvas.text(Font::Text, NOTE, x + 18, middle, DIM, state, Align::Left, room);
		}
	}
	const Box bar = one_line ? Box{ box.x + 100, middle - 6, box.w - 116 - std::max(said, 130.0f), 12 } : Box{ box.x, box.y + 34, box.w, box.h - (full ? 66 : 40) };
	if (!failing)
		return draw_space(canvas, bar, drive, 1, full);
	canvas.fill(bar, WARM, 0.5f, std::min(bar.h / 2, small_radius()));
}

void Interface::draw_alarm(Canvas &canvas, const char *title, const char *note) const
{
	const Box box = { INSIDE, 144, INSIDE_WIDTH, 118 };
	canvas.fill(box, 0x4A1F1C, 1, radius());
	canvas.path_outline(ICON_WARNING, { box.x + 22, box.y + 20, 1.6f, 1.6f }, 0xFFB4A8, 2.6f);
	canvas.text(Font::DisplayExtraBold, HEAD, box.x + 82, box.y + 32, 0xFFE9E5, texts_.get(title), Align::Left, box.w - 106);
	canvas.paragraph(Font::Text, NOTE, box.x + 82, box.y + 64, 0xFFCFC7, texts_.get(note), box.w - 106, 2);
}

bool Interface::set_drive_health(const DriveHealth &health)
{
	drive_health_ = health;
	const int sectors = static_cast<int>(std::min<uint64_t>(uint64_t{ health.moved_sectors } + health.unreadable_sectors, 1'000'000'000));
	if (health.state == DriveHealth::Failing)
		say("hdd_failing_say"); // each time it opens, as what's on it is at stake
	else if (sectors > settings_.bad_sectors)
		say("hdd_worn_say", { std::to_string(sectors) }); // only as there are more of them
	return std::exchange(settings_.bad_sectors, sectors) != sectors;
}

void Interface::draw_system(Canvas &canvas, const Status &status) const
{
	const bool failing = drive_health_ && drive_health_->state == DriveHealth::Failing, bad = status.bad_memory || failing;
	if (bad)
		draw_alarm(canvas, failing ? "hdd_failing" : "memory_bad", failing ? "hdd_failing_note" : "memory_bad_note");
	constexpr float GAP = 12, END = 556, PAD = 18, EDGES = 10;
	const Box heat = { INSIDE, bad ? 274.0f : 136.0f, INSIDE_WIDTH, bad ? 156.0f : 260.0f };
	if (status.heat)
		draw_heat(canvas, heat, *status.heat);
	const float top = heat.y + heat.h + GAP, memory = (INSIDE_WIDTH - 2 * GAP) / 3;
	float left = INSIDE;
	if (status.memory_total) {
		canvas.fill({ left, top, memory, END - top }, raised(), 1, radius());
		draw_memory(canvas, { left + PAD, top + EDGES, memory - 2 * PAD, END - top - 2 * EDGES }, status.memory_used, status.memory_total);
		left += memory + GAP;
	}
	const auto shown = [](const Drive &drive) { return drive.kind <= Drive::External && drive.total_bytes; };
	const Box card = { left, top, INSIDE + INSIDE_WIDTH - left, END - top };
	canvas.fill(card, raised(), 1, radius());
	const float each = (card.h - 2 * EDGES) / static_cast<float>(std::max<std::ptrdiff_t>(1, std::count_if(drives_.begin(), drives_.end(), shown)));
	float y = card.y + EDGES;
	for (const Drive &drive : drives_) {
		if (!shown(drive))
			continue;
		draw_drive(canvas, { card.x + PAD, y, card.w - 2 * PAD, each }, drive, status.bad_memory && drive.kind == Drive::Internal);
		y += each;
	}
	const bool failed = update_.state == UpdateStatus::Failed;
	if (failed)
		canvas.path_outline(ICON_WARNING, { INSIDE, 566, 1, 1 }, WARM, 2);
	canvas.text(Font::TextSemiBold, BODY, INSIDE + (failed ? 34 : 0), 578, failed ? WARM : update_.state == UpdateStatus::Available ? STAR : INK, version_text(status.version), Align::Left,
		status.checking_memory ? 400 : INSIDE_WIDTH - 34);
	if (status.checking_memory)
		canvas.text(Font::Text, BODY, RIGHT - 32, 578, DIM, texts_.get("system_checking"), Align::Right);
}

} // namespace x360
