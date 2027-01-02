// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, Look: the theme, and the picker of a color of one's own.
#include "ui/interface.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/navigation.h"
#include "ui/style.h"

namespace x360 {
namespace {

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

// Lines of the look, after the themes: how many choices each has. The last of the colors and the backgrounds is one's own.
enum LookLine { Themes, Accent, Corners, Shadow, Transition, Speed, Ground, LOOK_LINES };
constexpr size_t LOOK_COUNTS[] = { 1, std::size(ACCENTS) + 1, std::size(CORNERS), std::size(SHADOWS), std::size(TRANSITIONS), std::size(SPEEDS), std::size(GROUNDS) + 1 };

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
	default: break;
	}
}

bool is_own(size_t line, size_t at) { return (line == Accent || line == Ground) && at + 1 == LOOK_COUNTS[line]; }

} // namespace

// On the choice the theme has.
void Interface::enter_look()
{
	look_at_ = chosen(theme_, look_line_);
	enter_themes();
}

// Once something is chosen: to the first of the next line.
void Interface::next_look_line()
{
	if (look_line_ >= Ground)
		return;
	look_line_++;
	look_at_ = 0;
}

// Back to the theme confirmed.
void Interface::undo_look()
{
	if (look_before_)
		theme_ = *look_before_;
	look_before_.reset();
}

// Going along a line shows each choice on all of the screen, and A confirms it.
void Interface::update_look(uint16_t pressed, Request &request)
{
	const Theme before = theme_;
	const size_t line = look_line_;
	const auto show = [&] {
		undo_look();
		if (is_own(look_line_, look_at_))
			return;
		look_before_ = theme_;
		choose(theme_, look_line_, look_at_);
	};
	if (pressed & BUTTON_X && can_save_look())
		return save_look();
	if (look_line_ == Themes && update_themes(pressed, request)) {
		// The press was theirs.
	} else if (pressed & (BUTTON_UP | BUTTON_DOWN)) {
		undo_look();
		const size_t from = look_line_;
		look_line_ = move_along(look_line_, LOOK_LINES, pressed);
		look_at_ = chosen(theme_, look_line_);
		// Into the themes by the side it came from.
		if (look_line_ == Themes)
			theme_at_ = from == Accent ? std::min(themes_.size(), THEMES_MAX - 1) / 3 * 3 : 0;
	} else if (pressed & BUTTON_LEFT) {
		if (look_at_ == 0) {
			inside_ = false;
		} else {
			look_at_--;
			show();
		}
	} else if (pressed & BUTTON_RIGHT) {
		look_at_ = (look_at_ + 1) % LOOK_COUNTS[look_line_];
		show();
	} else if (pressed & BUTTON_A) {
		if (is_own(look_line_, look_at_))
			return open_picker(look_line_ == Ground);
		undo_look();
		const Theme confirmed = theme_;
		choose(theme_, look_line_, look_at_);
		request.save_theme = theme_ != confirmed;
		next_look_line();
	}
	// Shows the transition only to who is choosing it: along the themes it would be the whole screen moving at each step.
	if ((line == Transition || line == Speed) && look_line_ == line && (theme_.transition != before.transition || theme_.transition_speed != before.transition_speed))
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
		picker_.reset();
	} else if (pressed & BUTTON_A) {
		picker_.reset();
		next_look_line();
		request.save_theme = true;
	}
}

void Interface::outline_look(Canvas &canvas, const Box &box, float corner, uint32_t color) const
{
	canvas.outline(box.grown(3), theme_.surface, outer(corner, 3), 3);
	canvas.outline(box.grown(4.3f), color, outer(corner, 4.3f), 1.4f, 0.8f);
}

// The themes, and under them what makes one's own, on a page that goes down.
void Interface::draw_look(Canvas &canvas, float seconds)
{
	constexpr float VALUES = 516, TOP = 190, HEADING = 50, TITLE_Y = 150;
	constexpr Box VIEW = { INSIDE - 8, 126, INSIDE_WIDTH + 16, 492 };
	const bool focused = inside_ && !covered();
	const Theme &kept = kept_look();
	canvas.clip(VIEW);
	// Each part's title goes along with it, and is at the top when it's its turn.
	const float top = TOP - look_scroll_, heading = draw_themes(canvas, top), last = heading + 14 - top + TOP - TITLE_Y, all = VIEW.h + last;
	canvas.text(Font::DisplayExtraBold, TITLE, INSIDE, TITLE_Y - look_scroll_, INK, texts_.get("look_themes"));
	if (themes_.size() >= THEMES_MAX)
		canvas.text(Font::Text, NOTE, INSIDE + INSIDE_WIDTH, TITLE_Y + 2 - look_scroll_, DIM, texts_.get("themes_full"), Align::Right);
	canvas.text(Font::DisplayExtraBold, TITLE, INSIDE, heading + 14, INK, texts_.get("look_own_title"));
	approach(look_scroll_, look_line_ == Themes ? 0 : last, seconds);
	const auto label = [&](float y, const char *key) { canvas.text(Font::Text, BODY, INSIDE, y, INK, texts_.get(key)); };
	const float first = heading + HEADING + 22;
	const float LINES_Y[] = { 0, first, first + 56, first + 109, first + 162, first + 215, first + 252 };
	const auto word = [&](const auto &list, size_t line, size_t at) {
		float x = VALUES, width = 0;
		for (size_t i = 0; i <= at; i++) {
			x += i ? width + 10 : 0;
			width = Canvas::text_width(Font::Text, BODY, texts_.get(list[i].name)) + 44;
		}
		return Box{ x, LINES_Y[line] - 21, width, 42 };
	};
	const auto place = [&](size_t line, size_t at) {
		const float step = static_cast<float>(at);
		switch (line) {
		case Accent: return Box{ VALUES + 6 + step * 70, LINES_Y[line] - 22, 44, 44 };
		case Corners: return word(CORNERS, line, at);
		case Shadow: return word(SHADOWS, line, at);
		case Transition: return word(TRANSITIONS, line, at);
		case Speed: return word(SPEEDS, line, at);
		case Ground: return Box{ VALUES + step * 136, LINES_Y[line], 122, 46 };
		default: return theme_box(top);
		}
	};
	const auto outline = [&](const Box &box, float corner, uint32_t color) { outline_look(canvas, box, corner, color); };
	const float ground_corner = std::min(radius(), 16.0f);
	const auto corner_of = [&](size_t line) { return line == Accent ? round(22) : line == Themes ? small_radius() : ground_corner; };
	const auto is_chosen = [&](size_t line, size_t at) { return focused && look_line_ == line && look_at_ == at; };
	// The one confirmed is marked, and what has the focus goes from one to another.
	const Box now = look_line_ == Themes ? place(look_line_, look_at_) : line_ring(place(look_line_, look_at_));
	const bool pictures = look_line_ == Accent || look_line_ == Ground || look_line_ == Themes;
	const auto pen = [&](float x, float y, uint32_t color) { canvas.path_outline(ICON_PEN, { x - 12, y - 12, 1, 1 }, color, 2); };

	constexpr const char *WORDS[] = { nullptr, nullptr, "look_corners", "look_shadow", "look_transition", "look_speed" };
	label(LINES_Y[Accent], "look_accent");
	for (size_t i = 0; i < LOOK_COUNTS[Accent]; i++) {
		const Box box = place(Accent, i);
		const bool own = is_own(Accent, i), used = own && chosen(kept, Accent) == i;
		const uint32_t color = !own ? ACCENTS[i] : used ? kept.accent : raised();
		canvas.fill(box, color, 1, round(22));
		if (own)
			pen(box.x + 22, box.y + 22, used ? text_color_on(color) : INK);
	}
	for (size_t line = Corners; line <= Speed; line++) {
		label(LINES_Y[line], WORDS[line]);
		canvas.fill(place(line, chosen(kept, line)), raised(), 1, small_radius());
	}
	if (focused && look_line_ >= Corners && look_line_ <= Speed)
		canvas.fill(now, theme_.accent, 1, small_radius());
	const auto words = [&](size_t line, const auto &list) {
		for (size_t i = 0; i < std::size(list); i++) {
			const Box box = place(line, i);
			canvas.text(Font::Text, BODY, box.x + box.w / 2, LINES_Y[line], is_chosen(line, i) ? text_color_on(theme_.accent) : INK, texts_.get(list[i].name), Align::Center);
		}
	};
	words(Corners, CORNERS);
	words(Shadow, SHADOWS);
	words(Transition, TRANSITIONS);
	words(Speed, SPEEDS);
	label(LINES_Y[Ground] + 23, "look_background");
	for (size_t i = 0; i < LOOK_COUNTS[Ground]; i++) {
		const Box box = place(Ground, i);
		const bool own = is_own(Ground, i), used = own && chosen(kept, Ground) == i;
		const float corner = ground_corner;
		if (!own)
			canvas.gradient(box, GROUNDS[i].top, GROUNDS[i].bottom, corner);
		else if (used)
			canvas.gradient(box, kept.background_top, kept.background_bottom, corner);
		else
			canvas.fill(box, raised(), 1, corner);
		if (own)
			pen(box.x + 61, box.y + 23, INK);
		else
			canvas.outline(box, INK, corner, 1, 0.12f);
		canvas.text(Font::Text, NOTE, box.x, box.y + 64, INK, texts_.get(own ? "look_own" : GROUNDS[i].name), Align::Left, 122);
	}
	for (const size_t line : { Accent, Ground })
		outline(place(line, chosen(kept, line)), corner_of(line), EDGE);
	if (focused && pictures)
		outline(now, corner_of(look_line_), theme_.accent);
	canvas.unclip();
	if (last > 0) {
		const Box track = { INSIDE + INSIDE_WIDTH + 14, VIEW.y + 16, 4, VIEW.h - 32 };
		const float part = track.h * VIEW.h / all;
		canvas.fill({ track.x, track.y + (track.h - part) * look_scroll_ / last, track.w, part }, focused ? theme_.accent : HINT, 1, 2);
	}
}

void Interface::draw_picker(Canvas &canvas) const
{
	draw_side(canvas, 1);
	constexpr float X = 1280 - PANEL + 32, W = PANEL - 64;
	const Hsv &color = picker_->color;
	canvas.text(Font::DisplayExtraBold, TITLE, X, 54, INK, texts_.get(picker_->background ? "picker_ground" : "look_own"));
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
		canvas.text(Font::TextSemiBold, CAP, key.x + 19, 438, DIM, right ? "RB" : "LB", Align::Center);
	}
	const Box sample = { X, 480, 86, 86 };
	canvas.fill(sample, shown, 1, radius());
	canvas.outline(sample, EDGE, radius(), 1.5f);
	canvas.text(Font::DisplayExtraBold, HEAD, sample.x + 43, sample.y + 43, picker_->background ? INK : text_color_on(shown), "Aa", Align::Center);
	char hex[8], rgb[32];
	snprintf(hex, sizeof hex, "#%06X", static_cast<unsigned>(shown));
	snprintf(rgb, sizeof rgb, "R %u  G %u  B %u", static_cast<unsigned>(shown >> 16), static_cast<unsigned>(shown >> 8 & 0xFF), static_cast<unsigned>(shown & 0xFF));
	canvas.text(Font::DisplayBold, HEAD, X + 104, 508, INK, hex);
	canvas.text(Font::Text, NOTE, X + 104, 541, DIM, rgb);
	const bool weak = contrast(theme_.accent, theme_.surface) < 3;
	canvas.paragraph(Font::Text, NOTE, X, 598, weak ? STAR : DIM, texts_.get(weak ? "picker_weak" : picker_->background ? "picker_dark" : "picker_used"), W, 2);
}

} // namespace x360
