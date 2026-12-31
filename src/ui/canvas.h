// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string_view>

#include "imgui.h"

namespace x360 {

enum class Font { DisplayExtraBold, DisplayBold, Text, TextSemiBold };
enum class Align { Left, Center, Right };

struct Box {
	float x = 0, y = 0, w = 0, h = 0;
	Box grown(float by) const { return { x - by, y - by, w + 2 * by, h + 2 * by }; }
};

// Draws on ImGui's background in the design's 1280x720 units, whatever the screen's size. Colors are 0xRRGGBB.
class Canvas {
public:
	// Loads the fonts into the current ImGui context, once.
	static void load_fonts();

	explicit Canvas(float width);

	void fill(const Box &box, uint32_t color, float alpha = 1, float radius = 0, ImDrawFlags corners = 0);
	void gradient(const Box &box, uint32_t top, uint32_t bottom);
	void outline(const Box &box, uint32_t color, float radius, float thickness, float alpha = 1);
	// Soft, falling a little below the box. strength is the theme's, 0 to 100.
	void shadow(const Box &box, float radius, int strength);
	void image(const Box &box, ImTextureRef texture, float radius, ImDrawFlags corners = 0, ImVec2 uv0 = { 0, 0 },
		ImVec2 uv1 = { 1, 1 });
	void circle(float x, float y, float radius, uint32_t color);
	// y is the line's middle. Text wider than max_width, if that's set, ends in an ellipsis. Returns the width drawn.
	float text(Font font, float size, float x, float y, uint32_t color, std::string_view text, Align align = Align::Left,
		float max_width = 0);
	static float text_width(Font font, float size, std::string_view text);

	void clip(const Box &box);
	void unclip();

private:
	ImVec2 at(float x, float y) const { return { x * scale_, y * scale_ }; }

	ImDrawList *list_;
	float scale_;
};

} // namespace x360
