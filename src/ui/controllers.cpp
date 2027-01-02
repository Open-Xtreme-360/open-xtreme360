// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, Controllers: the test, and the mapping of those the controllers plug-in drives.
#include "ui/interface.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/navigation.h"
#include "pad/models.h"
#include "ui/style.h"

namespace x360 {
namespace {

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

// The controller, on 440 by 300 units.
constexpr std::string_view OUTER =
	"M220 54 H172 C130 54 98 62 80 88 C58 120 36 172 26 224 C19 262 32 286 54 286 C86 286 98 238 130 219 C142 212 156 211 172 211 "
	"H268 C284 211 298 212 310 219 C342 238 354 286 386 286 C408 286 421 262 414 224 C404 172 382 120 360 88 C342 62 310 54 268 54Z",
						   TRIGGER = "M88 58 C91 47 104 40 122 37 C137 34.5 149 35 151 38.5 L152 41 C129 42.5 106 48.5 91 59Z",
						   BUMPER = "M71 83 C86 57 120 43.5 168 43.5 L168 48.5 C127 48.5 95 59 77 84Z",
						   GRIP = "M104 74 C82 116 60 164 52 214 C48 244 52 262 60 268";

} // namespace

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
	canvas.text(Font::DisplayExtraBold, TITLE, INSIDE, 158, INK, texts_.get(mapping_->asked() >= PadLX ? "map_move" : "pad_press", { output_name(texts_, mapping_->asked()) }), Align::Left, 460);
	canvas.text(Font::Text, BODY, INSIDE, 194, mapping_->repeated() ? STAR : DIM, texts_.get(mapping_->repeated() ? "map_repeated" : mapping_->steps() > 1 ? "map_note" : "map_one_note"),
		Align::Left, INSIDE_WIDTH);
	if (mapping_->steps() > 1)
		canvas.text(Font::TextSemiBold, BODY, RIGHT - 32, 146, DIM, texts_.get("map_step", { std::to_string(mapping_->step() + 1), std::to_string(mapping_->steps()) }), Align::Right);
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
		canvas.text(Font::DisplayExtraBold, TITLE, INSIDE, 158, INK, status.pads.empty() ? texts_.get("pad_none") : pad.name, Align::Left, INSIDE_WIDTH - 200);
	if (!mapping_ && (status.pads.empty() || testing()))
		canvas.text(Font::Text, BODY, INSIDE, 194, DIM, texts_.get(status.pads.empty() ? "pad_none_note" : "pad_note"), Align::Left, INSIDE_WIDTH);
	if (!mapping_ && !status.pads.empty())
		canvas.text(Font::TextSemiBold, BODY, RIGHT - 32, 158, DIM, texts_.get("pad_connected", { std::to_string(status.pads.size()) }), Align::Right);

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
			const float width = label.key[1] ? std::max(30.0f, Canvas::text_width(Font::DisplayExtraBold, CAP, label.key) + 18) : 30.0f;
			const std::string text = texts_.get(label.text);
			const float words = Canvas::text_width(Font::TextSemiBold, NOTE, text);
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
			default: canvas.text(Font::DisplayExtraBold, CAP, middle, row, ink, label.key, Align::Center); break;
			}
			canvas.text(Font::TextSemiBold, NOTE, edge + way * (width + 11), row, INK, text, on_right ? Align::Right : Align::Left);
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
	canvas.path(OUTER, place, INK, 0.13f);
	canvas.path_outline(OUTER, place, INK, 2, 0.6f);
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
		canvas.text(Font::DisplayExtraBold, CAP, px(cx), py(cy), has(button) ? text_color_on(theme_.accent) : 0x0D100F, name, Align::Center);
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

} // namespace x360
