// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>

#include "core/qr_code.h"
#include "imgui.h"
#include "ui/layout.h"

namespace x360 {

enum class Font { DisplayExtraBold, DisplayBold, Text, TextSemiBold, Logos }; // Logos has one in each letter, from A (tools/make_logos.py)
enum class Align { Left, Center, Right };

// Draws on ImGui's background in the design's 1280x720 units, whatever the screen's size. Colors are 0xRRGGBB.
class Canvas {
public:
	// Loads the fonts into the current ImGui context, once.
	static void load_fonts();
	// Draws some more of the letters that the other screens need, so that opening one isn't late. True once all are.
	static bool warm_up(float width);

	// Those that are read, not the titles, which are large already.
	static void set_large_text(bool on);
	// What lines of this size take more of than they usually do.
	static float line_growth(float size);

	explicit Canvas(float width);

	void fill(const Box &box, uint32_t color, float alpha = 1, float radius = 0, ImDrawFlags corners = 0);
	void gradient(const Box &box, uint32_t top, uint32_t bottom, float radius = 0);
	void across(const Box &box, uint32_t left, uint32_t right);
	// What a color picker shows: white to the color across, down to black.
	void tones(const Box &box, uint32_t color, float radius);
	void hues(const Box &box);
	void outline(const Box &box, uint32_t color, float radius, float thickness, float alpha = 1);
	// Soft, falling a little below the box. strength is the theme's, 0 to 100.
	void shadow(const Box &box, float radius, int strength);
	void image(const Box &box, ImTextureRef texture, float radius, ImDrawFlags corners = 0, ImVec2 uv0 = { 0, 0 },
		ImVec2 uv1 = { 1, 1 }, float alpha = 1);
	// A line over what it fills, which fades down to y = bottom. The points go from one side to the other.
	void area(std::span<const ImVec2> points, float bottom, uint32_t color, float thickness, float over = 0.5f);
	// On white paper, with the light border phones want. square is the side of each, which should be whole pixels at 720p and
	// 1080p: 2, 4 or 6.
	void qr_code(const QrCode &code, float x, float y, float square, float radius);
	void circle(float x, float y, float radius, uint32_t color, float alpha = 1);
	void ring(float x, float y, float radius, uint32_t color, float thickness, float alpha = 1);
	// A part of a ring, from the top and clockwise; 1 is all of it.
	void arc(float x, float y, float radius, uint32_t color, float thickness, float part);
	void line(std::initializer_list<ImVec2> points, uint32_t color, float thickness, float alpha = 1);
	// An SVG path of M, L, H, V, C, Q and Z, the first four in small letters too. Point (x, y) of the path's units lands
	// at left + x * across, top + y * down.
	struct Place {
		float left, top, across, down;
	};
	void path(std::string_view svg, const Place &place, uint32_t fill, float alpha);
	void path_outline(std::string_view svg, const Place &place, uint32_t color, float thickness, float alpha = 1);
	void star(float x, float y, float radius, uint32_t color);
	// y is the line's middle. Text wider than max_width, if that's set, ends in an ellipsis. Returns the width drawn.
	float text(Font font, float size, float x, float y, uint32_t color, std::string_view text, Align align = Align::Left,
		float max_width = 0);
	// Several lines, broken between words. y is the first one's middle; the last ends in an ellipsis if there's more.
	// Returns how many lines it took.
	int paragraph(Font font, float size, float x, float y, uint32_t color, std::string_view text, float width, int lines);
	static float text_width(Font font, float size, std::string_view text);

	// Takes what's drawn from a mark on to where it is on its way in: its share of the color, how far to the side and how
	// large around the middle.
	int mark() const;
	void enter(int mark, float alpha, float across, float size);

	// What's drawn from one to the other comes closer by this much, around the middle of the box: its texts too.
	void zoom(const Box &around, float size);
	void unzoom();

	void clip(const Box &box);
	void unclip();

private:
	template <typename End> void walk(std::string_view svg, const Place &place, End end);
	template <typename Shade> void shaded(const Box &box, float radius, Shade shade);
	ImVec2 at(float x, float y) const { return { x * scale_, y * scale_ }; }

	ImDrawList *list_;
	float scale_;
	int zoomed_from_ = 0;
	ImVec2 zoom_middle_;
	float zoom_ = 1;
};

} // namespace x360
