// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/canvas.h"

#include <cmath>
#include <string>

#include "ui/assets.h"

namespace x360 {
namespace {

// ImGui sizes a font by its line, the design by its em: Red Hat's lines are 1018 up and 305 down of 1000.
constexpr float LINE_OF_EM = 1.323f;
constexpr float PI = 3.14159265f;
constexpr char ELLIPSIS[] = "…";

ImFont *fonts[4];

ImFont *font_of(Font font) { return fonts[static_cast<int>(font)]; }

ImU32 rgba(uint32_t color, float alpha)
{
	return IM_COL32(color >> 16 & 0xFF, color >> 8 & 0xFF, color & 0xFF, static_cast<int>(alpha * 255.0f + 0.5f));
}

} // namespace

void Canvas::load_fonts()
{
	const std::string_view files[] = { assets::display_extra_bold(), assets::display_bold(), assets::text_regular(),
		assets::text_semi_bold() };
	for (int i = 0; i < 4; i++) {
		ImFontConfig config;
		config.FontDataOwnedByAtlas = false;
		fonts[i] = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<char *>(files[i].data()),
			static_cast<int>(files[i].size()), 0.0f, &config);
	}
}

Canvas::Canvas(float width) : list_(ImGui::GetBackgroundDrawList()), scale_(width / 1280.0f) {}

void Canvas::fill(const Box &box, uint32_t color, float alpha, float radius, ImDrawFlags corners)
{
	list_->AddRectFilled(at(box.x, box.y), at(box.x + box.w, box.y + box.h), rgba(color, alpha), radius * scale_, corners);
}

void Canvas::gradient(const Box &box, uint32_t top, uint32_t bottom)
{
	const ImU32 a = rgba(top, 1), b = rgba(bottom, 1);
	list_->AddRectFilledMultiColor(at(box.x, box.y), at(box.x + box.w, box.y + box.h), a, a, b, b);
}

void Canvas::outline(const Box &box, uint32_t color, float radius, float thickness, float alpha)
{
	const float half = thickness / 2;
	list_->PathRect(at(box.x + half, box.y + half), at(box.x + box.w - half, box.y + box.h - half),
		std::max(0.0f, radius - half) * scale_);
	list_->PathStroke(rgba(color, alpha), thickness * scale_, ImDrawFlags_Closed);
}

void Canvas::shadow(const Box &box, float radius, int strength)
{
	// Layers that add up, a little wider each, stand for a blur.
	constexpr int LAYERS = 6;
	const float reach = 5.0f + static_cast<float>(strength) * 0.18f;
	const float alpha = static_cast<float>(strength) * 0.0016f;
	for (int i = 0; strength > 0 && i < LAYERS; i++) {
		const float grow = reach * (static_cast<float>(i) / (LAYERS - 1) - 0.35f);
		Box layer = box.grown(grow);
		layer.y += 3.0f + static_cast<float>(strength) * 0.07f;
		fill(layer, 0x000000, alpha, std::max(0.0f, radius + grow));
	}
}

void Canvas::image(const Box &box, ImTextureRef texture, float radius, ImDrawFlags corners, ImVec2 uv0, ImVec2 uv1,
	float alpha)
{
	list_->AddImageRounded(texture, at(box.x, box.y), at(box.x + box.w, box.y + box.h), uv0, uv1, rgba(0xFFFFFF, alpha),
		radius * scale_, corners);
}

void Canvas::circle(float x, float y, float radius, uint32_t color, float alpha)
{
	list_->AddCircleFilled(at(x, y), radius * scale_, rgba(color, alpha));
}

void Canvas::star(float x, float y, float radius, uint32_t color)
{
	ImVec2 points[10];
	for (int i = 0; i < 10; i++) {
		const float angle = static_cast<float>(i) * PI / 5 - PI / 2, reach = i % 2 ? radius * 0.45f : radius;
		points[i] = at(x + std::cos(angle) * reach, y + std::sin(angle) * reach);
	}
	list_->AddConcavePolyFilled(points, 10, rgba(color, 1));
}

float Canvas::text_width(Font font, float size, std::string_view text)
{
	return font_of(font)->CalcTextSizeA(size * LINE_OF_EM, FLT_MAX, 0, text.data(), text.data() + text.size()).x;
}

float Canvas::text(Font font, float size, float x, float y, uint32_t color, std::string_view text, Align align, float max_width)
{
	std::string shortened;
	float width = text_width(font, size, text);
	if (max_width > 0 && width > max_width) {
		const char *end = text.data();
		const float room = std::max(1.0f, max_width - text_width(font, size, ELLIPSIS));
		(void)font_of(font)->CalcTextSizeA(size * LINE_OF_EM, room, 0, text.data(), text.data() + text.size(), &end);
		shortened.assign(text.data(), end);
		while (shortened.ends_with(' '))
			shortened.pop_back();
		text = shortened += ELLIPSIS;
		width = text_width(font, size, text);
	}
	const float left = align == Align::Left ? x : align == Align::Center ? x - width / 2 : x - width;
	// Whole pixels keep the letters sharp.
	ImVec2 position = at(left, y - size * LINE_OF_EM / 2);
	position = { std::round(position.x), std::round(position.y) };
	list_->AddText(font_of(font), size * LINE_OF_EM * scale_, position, rgba(color, 1), text.data(), text.data() + text.size());
	return width;
}

void Canvas::clip(const Box &box) { list_->PushClipRect(at(box.x, box.y), at(box.x + box.w, box.y + box.h), true); }

void Canvas::unclip() { list_->PopClipRect(); }

} // namespace x360
