// SPDX-License-Identifier: GPL-3.0-or-later
// The Settings tab: controllers, look, language, network and system.
#include <iterator>

#include "core/clock.h"
#include "core/navigation.h"
#include "pad/models.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr float PANE = 356, PANE_WIDTH = RIGHT - PANE, INSIDE = PANE + 32, INSIDE_WIDTH = PANE_WIDTH - 64;

constexpr uint32_t ACCENTS[] = { 0x4CCB6C, 0x5AA9FF, 0xFF9A4D, 0xFF86B0, 0xF2CF4A, 0xF3F5F4 };
constexpr struct {
	const char *name;
	uint32_t top, bottom, surface;
} GROUNDS[] = {
	{ "ground_graphite", 0x151918, 0x151918, 0x222827 },
	{ "ground_night", 0x1A2A3F, 0x0C121B, 0x1C2736 },
	{ "ground_plum", 0x352139, 0x150F18, 0x2B2030 },
	{ "ground_forest", 0x1B3A2B, 0x0C130F, 0x1B2822 },
};
constexpr struct {
	const char *name;
	int value;
} CORNERS[] = { { "corners_straight", 0 }, { "corners_light", 8 }, { "corners_soft", 16 }, { "corners_round", 26 } },
  SHADOWS[] = { { "shadow_none", 0 }, { "shadow_light", 40 }, { "shadow_strong", 100 } },
  TRANSITIONS[] = { { "transition_none", 0 }, { "transition_fade", 1 }, { "transition_slide", 2 }, { "transition_grow", 3 } },
  SPEEDS[] = { { "speed_fast", 0 }, { "speed_normal", 1 }, { "speed_slow", 2 } };

// Lines of the look: how many choices each has. The last of the colors and the backgrounds is one's own.
enum LookLine { Accent, Corners, Shadow, Transition, Speed, Ground, Reset, LOOK_LINES };
constexpr size_t LOOK_COUNTS[] = { std::size(ACCENTS) + 1, std::size(CORNERS), std::size(SHADOWS), std::size(TRANSITIONS), std::size(SPEEDS), std::size(GROUNDS) + 1, 1 };

template <typename List> size_t nearest(const List &list, int value)
{
	size_t best = 0;
	for (size_t i = 0; i < std::size(list); i++) {
		if (std::abs(list[i].value - value) < std::abs(list[best].value - value))
			best = i;
	}
	return best;
}

// Which choice the theme has on a line; the last where it's a color of one's own.
size_t chosen(const Theme &theme, size_t line)
{
	switch (line) {
	case Accent: return static_cast<size_t>(std::find(std::begin(ACCENTS), std::end(ACCENTS), theme.accent) - std::begin(ACCENTS));
	case Corners: return nearest(CORNERS, theme.corner_radius);
	case Shadow: return nearest(SHADOWS, theme.shadow);
	case Transition: return nearest(TRANSITIONS, theme.transition);
	case Speed: return nearest(SPEEDS, theme.transition_speed);
	case Ground:
		return static_cast<size_t>(std::find_if(std::begin(GROUNDS), std::end(GROUNDS), [&](const auto &ground) {
			return ground.top == theme.background_top && ground.bottom == theme.background_bottom && ground.surface == theme.surface;
		}) - std::begin(GROUNDS));
	default: return 0;
	}
}

void choose(Theme &theme, size_t line, size_t at)
{
	switch (line) {
	case Accent: theme.accent = ACCENTS[at]; break;
	case Corners: theme.corner_radius = CORNERS[at].value; break;
	case Shadow: theme.shadow = SHADOWS[at].value; break;
	case Transition: theme.transition = TRANSITIONS[at].value; break;
	case Speed: theme.transition_speed = SPEEDS[at].value; break;
	case Ground:
		theme.background_top = GROUNDS[at].top;
		theme.background_bottom = GROUNDS[at].bottom;
		theme.surface = GROUNDS[at].surface;
		break;
	default: theme = {}; break;
	}
}

// What can be mapped, by its name here.
struct Output {
	PadOutput output;
	const char *name;
	bool is_key; // rather than what's printed on the controller
};
constexpr Output OUTPUTS[] = { { PadA, "A", false }, { PadB, "B", false }, { PadX, "X", false }, { PadY, "Y", false }, { PadLB, "LB", false }, { PadRB, "RB", false },
	{ PadLT, "LT", false }, { PadRT, "RT", false }, { PadBack, "BACK", false }, { PadStart, "START", false }, { PadUp, "map_up", true },
	{ PadDown, "map_down", true }, { PadLeft, "map_left", true }, { PadRight, "map_right", true }, { PadLX, "map_left_x", true }, { PadLY, "map_left_y", true },
	{ PadRX, "map_right_x", true }, { PadRY, "map_right_y", true }, { PadLS, "map_left_click", true }, { PadRS, "map_right_click", true }, { PadGuide, "map_guide", true } };
static_assert(std::size(OUTPUTS) == PadOutputCount);

std::string output_name(const Texts &texts, PadOutput output)
{
	const Output &found = *std::find_if(std::begin(OUTPUTS), std::end(OUTPUTS), [&](const Output &one) { return one.output == output; });
	return found.is_key ? texts.get(found.name) : found.name;
}

// One with this alone pressed.
Pad pad_with(PadOutput output)
{
	static constexpr uint16_t BITS[PadLT] = { BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT, BUTTON_START, BUTTON_BACK, BUTTON_LEFT_THUMB, BUTTON_RIGHT_THUMB,
		BUTTON_LEFT_SHOULDER, BUTTON_RIGHT_SHOULDER, 0, BUTTON_A, BUTTON_B, BUTTON_X, BUTTON_Y };
	constexpr int16_t ALL = 32767;
	Pad pad;
	pad.guide = output == PadGuide;
	pad.buttons = output < PadLT ? BITS[output] : uint16_t{ 0 };
	pad.left_trigger = output == PadLT ? 255 : 0;
	pad.right_trigger = output == PadRT ? 255 : 0;
	pad.left_x = output == PadLX ? ALL : 0;
	pad.left_y = output == PadLY ? ALL : 0;
	pad.right_x = output == PadRX ? ALL : 0;
	pad.right_y = output == PadRY ? ALL : 0;
	return pad;
}

// Of what goes on the next press.
constexpr uint8_t RUMBLES[] = { 100, 50, 0 }, DEAD_ZONES[] = { 0, 20, 38, 64 };
template <size_t COUNT> uint8_t after(const uint8_t (&values)[COUNT], uint8_t now)
{
	const auto at = std::find(std::begin(values), std::end(values), now);
	return at == std::end(values) || at + 1 == std::end(values) ? values[0] : at[1];
}

bool is_own(size_t line, size_t at) { return (line == Accent || line == Ground) && at + 1 == LOOK_COUNTS[line]; }

// The controller, on 440 by 300 units.
constexpr std::string_view BODY =
	"M220 54 H172 C130 54 98 62 80 88 C58 120 36 172 26 224 C19 262 32 286 54 286 C86 286 98 238 130 219 C142 212 156 211 172 211 "
	"H268 C284 211 298 212 310 219 C342 238 354 286 386 286 C408 286 421 262 414 224 C404 172 382 120 360 88 C342 62 310 54 268 54Z",
						   TRIGGER = "M88 58 C91 47 104 40 122 37 C137 34.5 149 35 151 38.5 L152 41 C129 42.5 106 48.5 91 59Z",
						   BUMPER = "M71 83 C86 57 120 43.5 168 43.5 L168 48.5 C127 48.5 95 59 77 84Z",
						   GRIP = "M104 74 C82 116 60 164 52 214 C48 244 52 262 60 268";

} // namespace

void Interface::update_setup(uint16_t pressed, Request &request)
{
	if (!inside_) {
		if (pressed & BUTTON_B)
			return go_to(Home);
		if (pressed & BUTTON_UP && section_ > 0)
			section_ = static_cast<Section>(section_ - 1);
		if (pressed & BUTTON_DOWN && section_ + 1 < SECTION_COUNT)
			section_ = static_cast<Section>(section_ + 1);
		if (pressed & (BUTTON_A | BUTTON_RIGHT) && section_ != System) {
			inside_ = true;
			look_at_ = chosen(theme_, look_line_);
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
		if (pressed & BUTTON_UP && language_line_ > 0)
			language_line_--;
		if (pressed & BUTTON_DOWN && language_line_ + 1 < languages_.size())
			language_line_++;
		if (pressed & BUTTON_LEFT)
			inside_ = false;
		if (pressed & BUTTON_A) {
			choose_language(language_line_);
			request.save_settings = true;
		}
		break;
	case General: return update_general(pressed, request);
	case Network:
		if (pressed & BUTTON_UP && network_line_)
			network_line_--;
		if (pressed & BUTTON_DOWN && settings_.ftp && network_line_ < 2)
			network_line_++;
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
}

// Going along a line applies each choice, so that all of the screen shows how it looks.
void Interface::update_look(uint16_t pressed, Request &request)
{
	const Theme before = theme_;
	if (pressed & (BUTTON_UP | BUTTON_DOWN)) {
		if (pressed & BUTTON_UP && look_line_ > 0)
			look_line_--;
		else if (pressed & BUTTON_DOWN && look_line_ + 1 < LOOK_LINES)
			look_line_++;
		look_at_ = chosen(theme_, look_line_);
	} else if (pressed & BUTTON_LEFT) {
		if (look_at_ == 0)
			inside_ = false;
		else
			choose(theme_, look_line_, --look_at_);
	} else if (pressed & BUTTON_RIGHT && look_at_ + 1 < LOOK_COUNTS[look_line_]) {
		look_at_++;
		if (!is_own(look_line_, look_at_))
			choose(theme_, look_line_, look_at_);
	} else if (pressed & BUTTON_A) {
		if (is_own(look_line_, look_at_))
			return open_picker(look_line_ == Ground);
		choose(theme_, look_line_, look_at_);
	}
	request.save_theme = theme_ != before;
	// Shows the one just chosen.
	if (theme_.transition != before.transition || theme_.transition_speed != before.transition_speed)
		entering_ = 0;
}

void Interface::open_picker(bool background)
{
	// A gray has no hue to start from.
	Hsv color = hsv_of(background ? theme_.background_top : theme_.accent);
	if (background)
		color.value = std::min(1.0f, color.value / 0.42f);
	if (color.saturation < 0.1f)
		color = background ? Hsv{ 225, 0.55f, 0.5f } : Hsv{ 180, 0.7f, 0.9f };
	picker_ = Picker{ background, color, theme_ };
	apply_picker();
}

void Interface::apply_picker()
{
	if (!picker_->background) {
		theme_.accent = color_of(picker_->color);
		return;
	}
	Hsv dark = picker_->color;
	dark.value *= 0.42f;
	set_background(theme_, color_of(dark));
}

void Interface::update_picker(uint16_t pressed, Request &request)
{
	constexpr float STEP = 1 / 20.0f, HUE_STEP = 10;
	Hsv &color = picker_->color;
	const auto move = [&](float &value, float by) { value = std::clamp(value + by, 0.0f, 1.0f); };
	if (pressed & BUTTON_LEFT)
		move(color.saturation, -STEP);
	if (pressed & BUTTON_RIGHT)
		move(color.saturation, STEP);
	if (pressed & BUTTON_UP)
		move(color.value, STEP);
	if (pressed & BUTTON_DOWN)
		move(color.value, -STEP);
	if (pressed & BUTTON_LEFT_SHOULDER)
		color.hue = std::fmod(color.hue + 360 - HUE_STEP, 360.0f);
	if (pressed & BUTTON_RIGHT_SHOULDER)
		color.hue = std::fmod(color.hue + HUE_STEP, 360.0f);
	apply_picker();
	if (pressed & BUTTON_B) {
		theme_ = picker_->before;
		look_at_ = chosen(theme_, look_line_);
		picker_.reset();
	} else if (pressed & BUTTON_A) {
		picker_.reset();
		request.save_theme = true;
	}
}

void Interface::draw_setup(Canvas &canvas, const Status &status)
{
	const char *const NAMES[SECTION_COUNT] = { "settings_controllers", "settings_look", "settings_language", "settings_general", "settings_network", "settings_system" };
	for (int i = 0; i < SECTION_COUNT; i++) {
		const Box row = { LEFT, 116 + static_cast<float>(i) * 62.5f, 260, 56 };
		const bool here = i == section_, lit = here && !inside_ && !covered();
		if (here)
			canvas.fill(row, lit ? theme_.accent : raised(), 1, small_radius());
		canvas.text(Font::TextSemiBold, 22, row.x + 18, row.y + 28, lit ? text_color_on(theme_.accent) : INK, texts_.get(NAMES[i]), Align::Left, 224);
	}
	const Box pane = { PANE, 116, PANE_WIDTH, 504 };
	canvas.shadow(pane, radius(), theme_.shadow);
	canvas.fill(pane, theme_.surface, 1, radius());
	if (testing()) {
		canvas.outline(pane.grown(4), theme_.background_bottom, radius() + 4, 4);
		canvas.outline(pane.grown(8), theme_.accent, radius() + 8, 4);
	}
	switch (section_) {
	case Controllers: draw_controllers(canvas, status); break;
	case Look: draw_look(canvas); break;
	case Tongue: draw_language(canvas); break;
	case General: draw_general(canvas); break;
	case Network: draw_network(canvas, status); break;
	default: draw_system(canvas, status); break;
	}
}

bool Interface::testing() const { return tab_ == Setup && section_ == Controllers && inside_; }

void Interface::set_controllers(ControllersLink *link)
{
	if (link == controllers_)
		return;
	mapping_.reset();
	mappable_.clear();
	controllers_ = link;
	if (controllers_)
		controllers_->quiet = 0;
}

void Interface::open_pad_sheet(int place, size_t selected)
{
	const PadProfile now = controllers_->pads[place].profile;
	const uint32_t model = controllers_->pads[place].model;
	Sheet sheet;
	sheet.title = pad_name(model);
	sheet.selected = selected;
	sheet.items.push_back({ texts_.get("map_all"), false, [this, place](Request &) { map(place, std::nullopt); } });
	sheet.items.push_back({ texts_.get("map_one"), false, [this, place](Request &) {
		Sheet outputs;
		outputs.title = texts_.get("map_one");
		for (const Output &one : OUTPUTS)
			outputs.items.push_back({ output_name(texts_, one.output), false, [this, place, output = one.output](Request &) { map(place, output); } });
		open_sheet(std::move(outputs));
	} });
	// Each press goes to the next value, and the sheet stays.
	const auto add = [&](std::string text, auto change) {
		sheet.items.push_back({ std::move(text), false, [this, place, now, change, at = sheet.items.size()](Request &request) {
			PadProfile next = now;
			change(next);
			request.save_profiles = keep_profile(*controllers_, next);
			controllers_->pads[place].profile = next; // the driver's own comes with the next report
			open_pad_sheet(place, at);
		} });
	};
	const auto invert = [](PadProfile &next, PadOutput output) {
		uint8_t &kind = next.from[output].kind;
		if (kind == FromAxis || kind == FromAxisBack)
			kind = kind == FromAxis ? FromAxisBack : FromAxis;
	};
	add(texts_.get("map_rumble", { std::to_string(now.rumble) }), [](PadProfile &next) { next.rumble = after(RUMBLES, next.rumble); });
	add(texts_.get("pad_dead_zone", { std::to_string((now.dead[0] * 100 + 127) / 255) }), [](PadProfile &next) { next.dead[0] = next.dead[1] = after(DEAD_ZONES, next.dead[0]); });
	add(texts_.get("map_invert_left"), [invert](PadProfile &next) { invert(next, PadLY); });
	add(texts_.get("map_invert_right"), [invert](PadProfile &next) { invert(next, PadRY); });
	if (own_profile(*controllers_, model)) {
		sheet.items.push_back({ texts_.get("map_automatic"), true, [this, model](Request &request) {
			drop_profile(*controllers_, model);
			request.save_profiles = true;
			say("map_was_dropped");
		} });
	}
	open_sheet(std::move(sheet));
}

void Interface::map(int place, std::optional<PadOutput> only)
{
	const PadProfile now = controllers_->pads[place].profile;
	mapping_.emplace(only ? PadMapping(now, *only) : PadMapping(now));
	mapping_place_ = place;
	controllers_->quiet = 1u << place;
}

void Interface::stop_mapping()
{
	mapping_.reset();
	controllers_->quiet = 0;
}

void Interface::follow_mapping(const Status &status, float seconds)
{
	mappable_.clear();
	for (const Pad &pad : status.pads) {
		if (pad.place >= 0)
			mappable_.push_back(pad.place);
	}
	if (!mapping_)
		return;
	const ControllerShown &pad = controllers_->pads[mapping_place_];
	if (!pad.kind)
		return stop_mapping();
	mapping_->update(pad.moved, seconds);
	if (!mapping_->ended())
		return;
	if (mapping_->good() && keep_profile(*controllers_, mapping_->profile())) {
		profiles_changed_ = true;
		say("map_done");
	} else {
		say("map_nothing");
	}
	stop_mapping();
}

void Interface::draw_mapping(Canvas &canvas) const
{
	canvas.text(Font::DisplayExtraBold, 32, INSIDE, 158, INK, texts_.get(mapping_->asked() >= PadLX ? "map_move" : "pad_press", { output_name(texts_, mapping_->asked()) }), Align::Left, 460);
	canvas.text(Font::Text, 19, INSIDE, 194, mapping_->repeated() ? STAR : DIM, texts_.get(mapping_->repeated() ? "map_repeated" : mapping_->steps() > 1 ? "map_note" : "map_one_note"),
		Align::Left, INSIDE_WIDTH);
	if (mapping_->steps() > 1)
		canvas.text(Font::TextSemiBold, 19, RIGHT - 32, 146, DIM, texts_.get("map_step", { std::to_string(mapping_->step() + 1), std::to_string(mapping_->steps()) }), Align::Right);
	meter(canvas, { RIGHT - 32 - 120, 166, 120, 6 }, mapping_->time_left(), theme_.accent);
}

// What's pressed lights up, so that this is also where to see whether a controller works.
void Interface::draw_controllers(Canvas &canvas, const Status &status) const
{
	// While one is mapped, what it's asked for lights up instead.
	const std::vector<Pad> pads = mapping_ ? std::vector<Pad>{ pad_with(mapping_->asked()) } : status.pads;
	const Pad none, &pad = pads.empty() ? none : pads[0];
	uint16_t held = 0;
	for (const Pad &one : pads)
		held |= one.buttons;
	if (mapping_)
		draw_mapping(canvas);
	else
		canvas.text(Font::DisplayExtraBold, 32, INSIDE, 158, INK, status.pads.empty() ? texts_.get("pad_none") : pad.name, Align::Left, 420);
	if (!mapping_)
		canvas.text(Font::Text, 19, INSIDE, 194, DIM, texts_.get(status.pads.empty() ? "pad_none_note" : testing() ? "pad_note" : "pad_test_note"), Align::Left, INSIDE_WIDTH);
	if (!mapping_ && !status.pads.empty())
		canvas.text(Font::TextSemiBold, 19, RIGHT - 32, 158, DIM, texts_.get("pad_connected", { std::to_string(status.pads.size()) }), Align::Right);

	// The drawing's own 860 by 352 units, with the controller in the middle at nine tenths.
	constexpr float SCALE = 0.93f, X = 386, Y = 262;
	const auto x = [](float at) { return X + at * SCALE; };
	const auto y = [](float at) { return Y + at * SCALE; };
	const Canvas::Place place = { x(232), y(40), 0.9f * SCALE, 0.9f * SCALE };
	const Canvas::Place mirror = { x(232 + 440 * 0.9f), y(40), -0.9f * SCALE, 0.9f * SCALE };
	const auto px = [&](float at) { return place.left + at * place.across; };
	const auto py = [&](float at) { return place.top + at * place.down; };

	constexpr int16_t MOVED = 12000;
	constexpr uint8_t PULLED = 40;
	bool left_stick = false, right_stick = false, left_trigger = false, right_trigger = false;
	for (const Pad &one : pads) {
		left_stick |= one.buttons & BUTTON_LEFT_THUMB || std::abs(int{ one.left_x }) > MOVED || std::abs(int{ one.left_y }) > MOVED;
		right_stick |= one.buttons & BUTTON_RIGHT_THUMB || std::abs(int{ one.right_x }) > MOVED || std::abs(int{ one.right_y }) > MOVED;
		left_trigger |= one.left_trigger > PULLED;
		right_trigger |= one.right_trigger > PULLED;
	}
	const uint32_t rest = 0xC9D0CC;
	const auto lit = [&](bool on) { return on ? theme_.accent : rest; };
	const auto has = [&](uint16_t button) { return (held & button) != 0; };

	struct Label {
		const char *key, *text;
		bool on;
		float line_y;
		std::initializer_list<ImVec2> path; // after the label, in the drawing's units
	};
	const Label left[] = {
		{ "BACK", "menu", has(BUTTON_BACK), 22, { { 406.6f, 22 }, { 406.6f, 135.4f } } },
		{ "LT", "pad_trigger", left_trigger, 66, { { 262, 66 }, { 262, 82.3f }, { 317.5f, 82.3f } } },
		{ "LB", "pad_previous_tab", has(BUTTON_LEFT_SHOULDER), 110, { { 302.2f, 110 } } },
		{ "LS", "pad_stick", left_stick, 154, { { 320.2f, 154 } } },
		{ "^", "pad_up", has(BUTTON_UP), 198, { { 244, 198 }, { 244, 180 }, { 378.7f, 180 } } },
		{ "<", "pad_left", has(BUTTON_LEFT), 242, { { 252, 242 }, { 252, 193 }, { 364.3f, 193 } } },
		{ "v", "pad_down", has(BUTTON_DOWN), 286, { { 386.8f, 286 }, { 386.8f, 213.7f } } },
		{ ">", "pad_right", has(BUTTON_RIGHT), 330, { { 418, 330 }, { 418, 193 }, { 407.5f, 193 } } },
	};
	const Label right[] = {
		{ "START", "options", has(BUTTON_START), 22, { { 453.4f, 22 }, { 453.4f, 135.4f } } },
		{ "RT", "pad_trigger", right_trigger, 66, { { 598, 66 }, { 598, 82.3f }, { 542.5f, 82.3f } } },
		{ "RB", "pad_next_tab", has(BUTTON_RIGHT_SHOULDER), 110, { { 557.8f, 110 } } },
		{ "Y", "action_details", has(BUTTON_Y), 154, { { 620, 154 }, { 620, 119.2f }, { 529.9f, 119.2f } } },
		{ "B", "action_back", has(BUTTON_B), 198, { { 612, 198 }, { 612, 142.6f }, { 553.3f, 142.6f } } },
		{ "A", "pad_confirm", has(BUTTON_A), 242, { { 604, 242 }, { 604, 166 }, { 529.9f, 166 } } },
		{ "X", "pad_action", has(BUTTON_X), 286, { { 500.5f, 286 }, { 500.5f, 153.4f } } },
		{ "RS", "pad_stick", right_stick, 330, { { 467.8f, 330 }, { 467.8f, 225.4f } } },
	};
	for (const bool on_right : { false, true }) {
		for (const Label &label : on_right ? right : left) {
			const float row = y(label.line_y), edge = on_right ? RIGHT - 24 : PANE + 24, way = on_right ? -1.0f : 1.0f;
			const float width = label.key[1] ? std::max(30.0f, Canvas::text_width(Font::DisplayExtraBold, 14, label.key) + 18) : 30.0f;
			const std::string text = texts_.get(label.text);
			const float words = Canvas::text_width(Font::TextSemiBold, 18, text);
			if (label.on)
				canvas.fill({ on_right ? edge - width - words - 24 : edge - 8, row - 19, width + words + 32, 38 }, raised(), 1, 12);
			const Box key = { on_right ? edge - width : edge, row - 15, width, 30 };
			canvas.outline(key, label.on ? theme_.accent : KEY_EDGE, 15, 2);
			const uint32_t ink = label.on ? theme_.accent : INK;
			const float middle = key.x + width / 2;
			// The fonts have no arrows.
			switch (label.key[0]) {
			case '^': canvas.path("M-5 4L0 -4L5 4Z", { middle, row, 1, 1 }, ink, 1); break;
			case 'v': canvas.path("M-5 -4L5 -4L0 4Z", { middle, row, 1, 1 }, ink, 1); break;
			case '<': canvas.path("M4 -5L4 5L-4 0Z", { middle, row, 1, 1 }, ink, 1); break;
			case '>': canvas.path("M-4 -5L4 0L-4 5Z", { middle, row, 1, 1 }, ink, 1); break;
			default: canvas.text(Font::DisplayExtraBold, 14, middle, row, ink, label.key, Align::Center); break;
			}
			canvas.text(Font::TextSemiBold, 18, edge + way * (width + 11), row, INK, text, on_right ? Align::Right : Align::Left);
			ImVec2 from = { edge + way * (width + words + 26), row };
			for (const ImVec2 point : label.path) {
				const ImVec2 to = { x(point.x), y(point.y) };
				canvas.line({ from, to }, label.on ? theme_.accent : INK, label.on ? 2.6f : 1.4f, label.on ? 1 : 0.34f);
				from = to;
			}
		}
	}

	canvas.path(TRIGGER, place, lit(left_trigger), 1);
	canvas.path(TRIGGER, mirror, lit(right_trigger), 1);
	canvas.path(BUMPER, place, lit(has(BUTTON_LEFT_SHOULDER)), 1);
	canvas.path(BUMPER, mirror, lit(has(BUTTON_RIGHT_SHOULDER)), 1);
	canvas.path(BODY, place, INK, 0.13f);
	canvas.path_outline(BODY, place, INK, 2, 0.6f);
	canvas.path_outline(GRIP, place, INK, 1.6f, 0.28f);
	canvas.path_outline(GRIP, mirror, INK, 1.6f, 0.28f);
	const float unit = place.across;
	const auto stick = [&](float cx, float cy, bool on, int16_t across, int16_t down) {
		canvas.circle(px(cx), py(cy), 29 * unit, 0x0D1110, 0.55f);
		canvas.ring(px(cx), py(cy), 29 * unit, INK, 2, 0.6f);
		const float sx = px(cx + static_cast<float>(across) / 32768 * 9), sy = py(cy - static_cast<float>(down) / 32768 * 9);
		canvas.circle(sx, sy, 21 * unit, lit(on));
		canvas.ring(sx, sy, 14 * unit, 0x0D1110, 2, 0.35f);
	};
	stick(130, 116, left_stick, pad.left_x, pad.left_y);
	stick(262, 176, right_stick, pad.right_x, pad.right_y);
	canvas.circle(px(172), py(170), 27 * unit, 0x0D1110, 0.4f);
	const auto arm = [&](float ax, float ay, float w, float h, uint16_t button) {
		canvas.fill({ px(ax), py(ay), w * unit, h * unit }, lit(has(button)), 1, 3 * unit);
	};
	arm(164, 162, 16, 16, 0);
	arm(164, 147, 16, 18, BUTTON_UP);
	arm(164, 175, 16, 18, BUTTON_DOWN);
	arm(149, 162, 18, 16, BUTTON_LEFT);
	arm(177, 162, 18, 16, BUTTON_RIGHT);
	const auto face = [&](float cx, float cy, uint16_t button, const char *name) {
		canvas.circle(px(cx), py(cy), 12.5f * unit, lit(has(button)));
		canvas.text(Font::DisplayExtraBold, 13, px(cx), py(cy), has(button) ? text_color_on(theme_.accent) : 0x0D100F, name, Align::Center);
	};
	face(318, 88, BUTTON_Y, "Y");
	face(344, 114, BUTTON_B, "B");
	face(318, 140, BUTTON_A, "A");
	face(292, 114, BUTTON_X, "X");
	canvas.ring(px(220), py(84), 14 * unit, INK, 2, 0.6f);
	canvas.ring(px(220), py(84), 6 * unit, pad.guide ? theme_.accent : INK, 2.4f, pad.guide ? 1 : 0.6f);
	canvas.fill({ px(184), py(108), 20 * unit, 12 * unit }, lit(has(BUTTON_BACK)), 1, 6 * unit);
	canvas.fill({ px(236), py(108), 20 * unit, 12 * unit }, lit(has(BUTTON_START)), 1, 6 * unit);
}

void Interface::draw_look(Canvas &canvas) const
{
	constexpr float VALUES = 516;
	const bool focused = inside_ && !covered();
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 150, INK, texts_.get("look_title"));
	const auto label = [&](float y, const char *key) { canvas.text(Font::Text, 20, INSIDE, y, INK, texts_.get(key)); };
	// What's on has a ring, and the one with the focus the accent's.
	const auto mark = [&](const Box &box, float corner, size_t line, size_t at) {
		const bool on = chosen(theme_, line) == at, here = focused && look_line_ == line && look_at_ == at;
		if (!on && !here)
			return;
		canvas.outline(box.grown(4), theme_.surface, corner + 4, 4);
		canvas.outline(box.grown(7), here ? theme_.accent : EDGE, corner + 7, 3);
	};
	const auto pen = [&](float x, float y, uint32_t color) { canvas.path_outline(ICON_PEN, { x - 12, y - 12, 1, 1 }, color, 2); };

	constexpr float ACCENT_Y = 206, GROUND_Y = 452;
	label(ACCENT_Y, "look_accent");
	for (size_t i = 0; i < LOOK_COUNTS[Accent]; i++) {
		const float x = VALUES + 28 + static_cast<float>(i) * 70;
		const bool own = is_own(Accent, i), used = own && chosen(theme_, Accent) == i;
		const uint32_t color = !own ? ACCENTS[i] : used ? theme_.accent : raised();
		canvas.circle(x, ACCENT_Y, 22, color);
		if (own)
			pen(x, ACCENT_Y, used ? text_color_on(color) : INK);
		mark({ x - 22, ACCENT_Y - 22, 44, 44 }, 22, Accent, i);
	}
	const auto words = [&](float y, size_t line, const auto &list, const char *name) {
		label(y, name);
		float x = VALUES;
		for (size_t i = 0; i < std::size(list); i++) {
			const std::string text = texts_.get(list[i].name);
			const float width = Canvas::text_width(Font::Text, 20, text) + 44;
			const bool on = chosen(theme_, line) == i;
			const Box box = { x, y - 21, width, 42 };
			if (on)
				canvas.fill(box, focused && look_line_ == line ? theme_.accent : raised(), 1, small_radius());
			canvas.text(Font::Text, 20, x + width / 2, y, on && focused && look_line_ == line ? text_color_on(theme_.accent) : INK, text, Align::Center);
			x += width + 10;
		}
	};
	words(261, Corners, CORNERS, "look_corners");
	words(312, Shadow, SHADOWS, "look_shadow");
	words(363, Transition, TRANSITIONS, "look_transition");
	words(414, Speed, SPEEDS, "look_speed");
	label(GROUND_Y + 23, "look_background");
	for (size_t i = 0; i < LOOK_COUNTS[Ground]; i++) {
		const Box box = { VALUES + static_cast<float>(i) * 136, GROUND_Y, 122, 46 };
		const bool own = is_own(Ground, i), used = own && chosen(theme_, Ground) == i;
		const float corner = std::min(radius(), 16.0f);
		if (!own)
			canvas.gradient(box, GROUNDS[i].top, GROUNDS[i].bottom, corner);
		else if (used)
			canvas.gradient(box, theme_.background_top, theme_.background_bottom, corner);
		else
			canvas.fill(box, raised(), 1, corner);
		if (own)
			pen(box.x + 61, box.y + 23, INK);
		else
			canvas.outline(box, INK, corner, 1, 0.12f);
		mark(box, corner, Ground, i);
		canvas.text(Font::Text, 18, box.x, GROUND_Y + 64, INK, texts_.get(own ? "look_own" : GROUNDS[i].name), Align::Left, 122);
	}
	const std::string reset = texts_.get("look_reset");
	button(canvas, { INSIDE, 552, Canvas::text_width(Font::TextSemiBold, 20, reset) + 48, 50 }, reset, focused && look_line_ == Reset);
}

void Interface::draw_picker(Canvas &canvas) const
{
	draw_side(canvas, 1);
	constexpr float X = 1280 - PANEL + 32, W = PANEL - 64;
	const Hsv &color = picker_->color;
	canvas.text(Font::DisplayExtraBold, 30, X, 54, INK, texts_.get(picker_->background ? "picker_ground" : "look_own"));
	const Box square = { X, 98, W, 300 };
	canvas.tones(square, color_of({ color.hue, 1, 1 }), radius());
	if (picker_->background)
		canvas.fill(square, 0x000000, 0.58f, radius());
	const float x = square.x + 12 + color.saturation * (W - 24), y = square.y + 12 + (1 - color.value) * (square.h - 24);
	const uint32_t shown = picker_->background ? theme_.background_top : theme_.accent;
	canvas.circle(x, y, 18, 0x0D100F);
	canvas.circle(x, y, 16, INK);
	canvas.circle(x, y, 12, shown);
	const Box hues = { X + 48, 424, W - 96, 28 };
	canvas.hues(hues);
	const float at = hues.x + color.hue / 360 * hues.w;
	canvas.fill({ at - 7, hues.y - 5, 14, hues.h + 10 }, 0x0D100F, 1, 7);
	canvas.outline({ at - 6, hues.y - 4, 12, hues.h + 8 }, INK, 6, 3);
	for (const bool right : { false, true }) {
		const Box key = { right ? X + W - 38 : X, 424, 38, 28 };
		canvas.outline(key, KEY_EDGE, 8, 2);
		canvas.text(Font::TextSemiBold, 15, key.x + 19, 438, DIM, right ? "RB" : "LB", Align::Center);
	}
	const Box sample = { X, 480, 86, 86 };
	canvas.fill(sample, shown, 1, radius());
	canvas.outline(sample, EDGE, radius(), 1.5f);
	canvas.text(Font::DisplayExtraBold, 26, sample.x + 43, sample.y + 43, picker_->background ? INK : text_color_on(shown), "Aa", Align::Center);
	char hex[8], rgb[32];
	snprintf(hex, sizeof hex, "#%06X", static_cast<unsigned>(shown));
	snprintf(rgb, sizeof rgb, "R %u  G %u  B %u", static_cast<unsigned>(shown >> 16), static_cast<unsigned>(shown >> 8 & 0xFF), static_cast<unsigned>(shown & 0xFF));
	canvas.text(Font::DisplayBold, 27, X + 104, 508, INK, hex);
	canvas.text(Font::Text, 18, X + 104, 541, DIM, rgb);
	const bool weak = contrast(theme_.accent, theme_.surface) < 3;
	canvas.paragraph(Font::Text, 17, X, 598, weak ? STAR : DIM, texts_.get(weak ? "picker_weak" : picker_->background ? "picker_dark" : "picker_used"), W, 2);
}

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

// What the launcher does by itself. Each line's name and what it does, and the switch it turns; the last is a list.
struct GeneralLine {
	const char *name, *note;
	bool Settings::*on;
};
constexpr GeneralLine GENERAL[] = {
	{ "option_update_check", "note_update_check", &Settings::check_updates },
	{ "option_auto_update", "note_auto_update", &Settings::auto_update },
	{ "option_set_clock", "note_set_clock", &Settings::set_clock },
	{ "option_time_zone", "note_time_zone", nullptr },
	{ "option_covers", "note_covers", nullptr },
};
constexpr size_t COVERS_LINE = std::size(GENERAL) - 1;

} // namespace

void Interface::update_general(uint16_t pressed, Request &request)
{
	if (pressed & BUTTON_UP && general_line_ > 0)
		general_line_--;
	if (pressed & BUTTON_DOWN && general_line_ + 1 < std::size(GENERAL))
		general_line_++;
	if (pressed & BUTTON_LEFT)
		inside_ = false;
	if (!(pressed & BUTTON_A))
		return;
	if (bool Settings::*const on = GENERAL[general_line_].on) {
		settings_.*on = !(settings_.*on);
		request.save_settings = true;
		return;
	}
	if (general_line_ == COVERS_LINE)
		return choose_covers();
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

void Interface::choose_covers()
{
	const auto type = [this] {
		ask_address(texts_.get("covers_add"), [this](Request &request, const std::string &address) {
			settings_.covers = address;
			request.save_settings = request.look_for_covers = true;
			say("covers_looking");
		});
	};
	if (settings_.covers.empty())
		return type();
	Sheet sheet;
	sheet.title = shown_url(settings_.covers);
	sheet.items.push_back({ texts_.get("server_look"), false, [this](Request &r) {
		r.look_for_covers = true;
		say("covers_looking");
	} });
	sheet.items.push_back({ texts_.get("covers_change"), false, [type](Request &) { type(); } });
	sheet.items.push_back({ texts_.get("covers_remove"), true, [this](Request &r) {
		settings_.covers.clear();
		r.save_settings = r.look_for_covers = true;
	} });
	open_sheet(std::move(sheet));
}

void Interface::draw_general(Canvas &canvas) const
{
	constexpr float FIRST = 196, PITCH = 64;
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 161, INK, texts_.get("general_title"));
	for (size_t i = 0; i < std::size(GENERAL); i++) {
		const GeneralLine &line = GENERAL[i];
		const Box box = { INSIDE, FIRST + static_cast<float>(i) * PITCH, INSIDE_WIDTH, 56 };
		const bool here = inside_ && general_line_ == i, lit = here && !covered();
		canvas.fill(box, lit ? theme_.accent : raised(), here || lit ? 1.0f : 0.55f, small_radius());
		const float middle = box.y + box.h / 2;
		const uint32_t ink = lit ? text_color_on(theme_.accent) : INK;
		canvas.text(Font::TextSemiBold, 21, box.x + 22, middle, ink, texts_.get(line.name), Align::Left, 520);
		if (!line.on) {
			const std::string zone = settings_.time_zone == Settings::CONSOLES_ZONE ? texts_.get("zone_console") : time_zone_name(settings_.time_zone);
			const std::string covers = settings_.covers.empty() ? texts_.get("covers_none") : shown_url(settings_.covers);
			canvas.text(Font::Text, 20, box.x + box.w - 22, middle, ink, i == COVERS_LINE ? covers : zone, Align::Right, 420);
			continue;
		}
		const Box track = { box.x + box.w - 78, middle - 16, 56, 32 };
		if (settings_.*line.on)
			canvas.fill(track, lit ? ink : theme_.accent, 1, 16);
		else
			canvas.outline(track, lit ? ink : EDGE, 16, 2.5f);
		canvas.circle(settings_.*line.on ? track.x + 40 : track.x + 16, middle, 10, settings_.*line.on ? (lit ? theme_.accent : text_color_on(theme_.accent)) : lit ? ink : EDGE);
	}
	canvas.paragraph(Font::Text, 19, INSIDE, 536, DIM, texts_.get(GENERAL[general_line_].note), INSIDE_WIDTH, 2);
}

void Interface::draw_network(Canvas &canvas, const Status &status) const
{
	const bool on = settings_.ftp;
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 161, INK, texts_.get("ftp_title"));
	canvas.text(Font::Text, 19, INSIDE, 198, DIM, texts_.get(on ? "ftp_on_note" : "ftp_off_note"), Align::Left, INSIDE_WIDTH);
	const Box box = { INSIDE, 241, INSIDE_WIDTH, 99 };
	canvas.fill(box, raised(), 1, radius());
	if (inside_ && network_line_ == 0) {
		canvas.outline(box.grown(4), theme_.surface, radius() + 4, 4);
		canvas.outline(box.grown(8), covered() ? EDGE : theme_.accent, radius() + 8, 4);
	}
	canvas.text(Font::DisplayBold, 24, box.x + 24, box.y + 35, INK, texts_.get("ftp_server"));
	canvas.text(Font::Text, 18, box.x + 24, box.y + 65, DIM, texts_.get(on ? "ftp_on" : "ftp_off"));
	const Box track = { box.x + box.w - 100, box.y + 28, 76, 42 };
	if (on)
		canvas.fill(track, theme_.accent, 1, 21);
	else
		canvas.outline(track, EDGE, 21, 3);
	canvas.circle(on ? track.x + 55 : track.x + 21, track.y + 21, 14, on ? text_color_on(theme_.accent) : EDGE);
	if (!on)
		return;
	canvas.text(Font::DisplayExtraBold, 38, INSIDE, 389, INK, status.ftp_address.empty() ? texts_.get("ftp_waiting") : "ftp://" + status.ftp_address);
	const auto row = [&](float y, const char *key, const std::string &value, bool here) {
		const Box line = { INSIDE, y - 27, INSIDE_WIDTH, 54 };
		if (here)
			canvas.fill(line, covered() ? raised() : theme_.accent, 1, small_radius());
		const uint32_t ink = here && !covered() ? text_color_on(theme_.accent) : INK;
		canvas.text(Font::Text, 20, line.x + 24, y, ink, texts_.get(key));
		canvas.text(Font::TextSemiBold, 20, line.x + line.w - 24, y, ink, value, Align::Right);
	};
	row(454, "ftp_user", status.ftp_user, false);
	row(511, "ftp_password", status.ftp_password, inside_ && network_line_ == 1);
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
