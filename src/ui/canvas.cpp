// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/canvas.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <iterator>
#include <span>
#include <string>

#include "imgui_internal.h"
#include "ui/assets.h"

namespace x360 {
namespace {

// ImGui sizes a font by its line, the design by its em: Red Hat's lines are 1018 up and 305 down of 1000.
constexpr float LINE_OF_EM = 1.323f;
constexpr float PI = 3.14159265f;
// ImGui keeps a table up to the highest letter that each size drew, 48 KB a size for these marks, which are past 8000.
// So they're drawn from where Windows-1252 has them, and letters from other alphabets still work as they are.
constexpr ImWchar MARKS[] = { 0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,
	0x017D, 0, 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178 };
constexpr ImWchar FIRST_MARK = 0x80, ELLIPSIS_MARK = 0x85;
constexpr char ELLIPSIS[] = "\xC2\x85";
constexpr float MEASURED = 32;

ImFont *fonts[5];
bool large_text = false;

float grown(float size)
{
	constexpr float MORE = 1.2f, MOST = 26;
	return large_text ? std::max(size, std::min(size * MORE, MOST)) : size;
}

ImFont *font_of(Font font) { return fonts[static_cast<int>(font)]; }

// The text with its marks moved there. All of those worth moving take three bytes that start with 0xE2, so most texts
// come back as they came.
std::string_view with_low_marks(std::string_view text, std::string &room)
{
	size_t at = text.find('\xE2');
	if (at == std::string_view::npos)
		return text;
	room.clear();
	for (size_t from = 0;;) {
		room.append(text.substr(from, at - from));
		if (at == std::string_view::npos)
			return room;
		from = at;
		if (text.size() - at >= 3) {
			const ImWchar mark = static_cast<ImWchar>(0x2000 | (text[at + 1] & 0x3F) << 6 | (text[at + 2] & 0x3F));
			if (const ImWchar *const found = std::find(std::begin(MARKS), std::end(MARKS), mark); found != std::end(MARKS)) {
				room += '\xC2';
				room += static_cast<char>(FIRST_MARK + (found - MARKS));
				from += 3;
			}
		}
		at = from < text.size() ? text.find('\xE2', from == at ? at + 1 : from) : std::string_view::npos;
	}
}

ImU32 rgba(uint32_t color, float alpha)
{
	return IM_COL32(color >> 16 & 0xFF, color >> 8 & 0xFF, color & 0xFF, static_cast<int>(alpha * 255.0f + 0.5f));
}

} // namespace

void Canvas::set_large_text(bool on) { large_text = on; }
float Canvas::line_growth(float size) { return grown(size) / size; }

void Canvas::load_fonts()
{
	ImGui::GetIO().Fonts->TexMinWidth = 2048;
	ImGui::GetIO().Fonts->TexMinHeight = 512;
	// Letters are white, so how much of each dot they cover is all there is to keep.
	ImGui::GetIO().Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
	const std::string_view files[] = { assets::display_extra_bold(), assets::display_bold(), assets::text_regular(),
		assets::text_semi_bold(), assets::logos() };
	for (size_t i = 0; i < std::size(files); i++) {
		ImFontConfig config;
		config.FontDataOwnedByAtlas = false;
		fonts[i] = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<char *>(files[i].data()),
			static_cast<int>(files[i].size()), 0.0f, &config);
		fonts[i]->EllipsisChar = ELLIPSIS_MARK;
		for (size_t mark = 0; mark < std::size(MARKS); mark++) {
			if (MARKS[mark])
				fonts[i]->AddRemapCodepoint(static_cast<ImWchar>(FIRST_MARK + mark), MARKS[mark]);
		}
	}
	// Room for all that warm_up() draws, and more: growing later takes longer than a frame.
	ImFontAtlasTextureRepack(ImGui::GetIO().Fonts, 2048, 768);
}

bool Canvas::warm_up(float width)
{
	using Clock = std::chrono::steady_clock;
	constexpr std::chrono::microseconds A_FRAME(1000);
	constexpr struct {
		Font font;
		float size;
	} USED[] = { { Font::Text, 20 }, { Font::Text, 18 }, { Font::TextSemiBold, 20 }, { Font::DisplayExtraBold, 30 }, { Font::DisplayBold, 24 },
		{ Font::TextSemiBold, 18 }, { Font::DisplayExtraBold, 24 }, { Font::DisplayBold, 20 }, { Font::DisplayBold, 30 } };
	constexpr char16_t LETTERS[] = u"eaoirsntdlucmpgvhfbzqjxkwyãáçéêíóõúâàôñü¿¡EAOIRSNTDLUCMPGVHFBZQJXKWY0123456789.,:;!?/-()%&+'\"\u0085ÁÇÉÊÍÓÕÚÂÀÔÑ";
	constexpr size_t COUNT = std::size(LETTERS) - 1;
	static size_t done = 0;
	for (const auto until = Clock::now() + A_FRAME; done < std::size(USED) * COUNT && Clock::now() < until; done++) {
		const auto &[font, size] = USED[done / COUNT];
		(void)font_of(font)->GetFontBaked(grown(size) * LINE_OF_EM * width / 1280.0f)->FindGlyph(LETTERS[done % COUNT]);
	}
	return done == std::size(USED) * COUNT;
}

Canvas::Canvas(float width) : list_(ImGui::GetBackgroundDrawList()), scale_(width / 1280.0f) {}

void Canvas::fill(const Box &box, uint32_t color, float alpha, float radius, ImDrawFlags corners)
{
	list_->AddRectFilled(at(box.x, box.y), at(box.x + box.w, box.y + box.h), rgba(color, alpha), radius * scale_, corners);
}

// A rounded box whose corners' colors come from shade(across, down), each from 0 to 1. It has to be linear in both.
template <typename Shade> void Canvas::shaded(const Box &box, float radius, Shade shade)
{
	const int first = list_->VtxBuffer.Size;
	fill(box, 0xFFFFFF, 1, radius);
	const ImVec2 start = at(box.x, box.y);
	for (ImDrawVert &vertex : std::span(list_->VtxBuffer.Data + first, list_->VtxBuffer.Data + list_->VtxBuffer.Size)) {
		const ImU32 color = shade(std::clamp((vertex.pos.x - start.x) / (box.w * scale_), 0.0f, 1.0f),
			std::clamp((vertex.pos.y - start.y) / (box.h * scale_), 0.0f, 1.0f));
		const ImU32 alpha = (color >> IM_COL32_A_SHIFT) * (vertex.col >> IM_COL32_A_SHIFT) / 255;
		vertex.col = (color & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
	}
}

void Canvas::gradient(const Box &box, uint32_t top, uint32_t bottom, float radius)
{
	const auto channel = [](uint32_t color, int shift) { return static_cast<float>(color >> shift & 0xFF); };
	shaded(box, radius, [&](float, float down) {
		const auto mixed = [&](int shift) {
			return static_cast<int>(channel(top, shift) + (channel(bottom, shift) - channel(top, shift)) * down + 0.5f);
		};
		return IM_COL32(mixed(16), mixed(8), mixed(0), 255);
	});
}

void Canvas::across(const Box &box, uint32_t left, uint32_t right)
{
	const ImU32 a = rgba(left, 1), b = rgba(right, 1);
	list_->AddRectFilledMultiColor(at(box.x, box.y), at(box.x + box.w, box.y + box.h), a, b, b, a);
}

void Canvas::tones(const Box &box, uint32_t color, float radius)
{
	shaded(box, radius, [&](float across, float) {
		const auto mixed = [&](int shift) {
			return static_cast<int>(255 + (static_cast<float>(color >> shift & 0xFF) - 255) * across + 0.5f);
		};
		return IM_COL32(mixed(16), mixed(8), mixed(0), 255);
	});
	shaded(box, radius, [](float, float down) { return IM_COL32(0, 0, 0, static_cast<int>(down * 255 + 0.5f)); });
}

void Canvas::hues(const Box &box)
{
	constexpr uint32_t STOPS[] = { 0xFF0000, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF, 0xFF00FF, 0xFF0000 };
	const float width = box.w / 6;
	for (int i = 0; i < 6; i++) {
		const float left = box.x + static_cast<float>(i) * width;
		const ImU32 a = rgba(STOPS[i], 1), b = rgba(STOPS[i + 1], 1);
		list_->AddRectFilledMultiColor(at(left, box.y), at(left + width, box.y + box.h), a, b, b, a);
	}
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

void Canvas::area(std::span<const ImVec2> points, float bottom, uint32_t color, float thickness, float over)
{
	constexpr float UNDER = 0.04f;
	if (points.size() < 2)
		return;
	const auto count = static_cast<int>(points.size());
	const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
	list_->PrimReserve(6 * (count - 1), 2 * count);
	const unsigned first = list_->_VtxCurrentIdx;
	for (unsigned i = 0; i + 1 < points.size(); i++) {
		for (const unsigned corner : { 0u, 1u, 3u, 0u, 3u, 2u })
			list_->PrimWriteIdx(static_cast<ImDrawIdx>(first + 2 * i + corner));
	}
	for (const ImVec2 &point : points) {
		list_->PrimWriteVtx(at(point.x, point.y), white, rgba(color, over));
		list_->PrimWriteVtx(at(point.x, bottom), white, rgba(color, UNDER));
	}
	for (const ImVec2 &point : points)
		list_->PathLineTo(at(point.x, point.y));
	list_->PathStroke(rgba(color, 1), thickness * scale_);
}

void Canvas::circle(float x, float y, float radius, uint32_t color, float alpha)
{
	list_->AddCircleFilled(at(x, y), radius * scale_, rgba(color, alpha));
}

void Canvas::ring(float x, float y, float radius, uint32_t color, float thickness, float alpha)
{
	list_->AddCircle(at(x, y), radius * scale_, rgba(color, alpha), 0, thickness * scale_);
}

void Canvas::arc(float x, float y, float radius, uint32_t color, float thickness, float part)
{
	constexpr float TOP = -IM_PI / 2;
	list_->PathArcTo(at(x, y), radius * scale_, TOP, TOP + 2 * IM_PI * part);
	list_->PathStroke(rgba(color, 1), thickness * scale_);
}

void Canvas::line(std::initializer_list<ImVec2> points, uint32_t color, float thickness, float alpha)
{
	for (const ImVec2 &point : points)
		list_->PathLineTo(at(point.x, point.y));
	list_->PathStroke(rgba(color, alpha), thickness * scale_);
}

// Calls end(closed) after each of the path's parts, which is then on the list's own path.
template <typename End> void Canvas::walk(std::string_view svg, const Place &place, End end)
{
	size_t i = 0;
	const auto skip = [&] {
		while (i < svg.size() && (svg[i] == ' ' || svg[i] == ','))
			i++;
	};
	const auto number = [&] {
		skip();
		const bool minus = i < svg.size() && svg[i] == '-';
		i += minus;
		float value = 0, unit = 1;
		for (bool fraction = false; i < svg.size() && ((svg[i] >= '0' && svg[i] <= '9') || (svg[i] == '.' && !fraction)); i++) {
			if (svg[i] == '.') {
				fraction = true;
				continue;
			}
			value = value * 10 + static_cast<float>(svg[i] - '0');
			unit *= fraction ? 10.0f : 1.0f;
		}
		return (minus ? -value : value) / unit;
	};
	const auto screen = [&](ImVec2 point) { return at(place.left + point.x * place.across, place.top + point.y * place.down); };
	const auto point = [&](ImVec2 from) {
		const float x = number();
		return ImVec2(from.x + x, from.y + number());
	};
	ImVec2 now = {}, start = {};
	char command = 0;
	for (skip(); i < svg.size(); skip()) {
		const char c = svg[i];
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
			command = c;
			i++;
		}
		const bool relative = command >= 'a';
		const ImVec2 from = relative ? now : ImVec2();
		switch (relative ? command - 32 : command) {
		case 'M':
			if (!list_->_Path.empty())
				end(false);
			now = start = point(from);
			list_->PathLineTo(screen(now));
			command = relative ? 'l' : 'L';
			break;
		case 'L': list_->PathLineTo(screen(now = point(from))); break;
		case 'H': now.x = from.x + number(); list_->PathLineTo(screen(now)); break;
		case 'V': now.y = from.y + number(); list_->PathLineTo(screen(now)); break;
		case 'C': {
			const ImVec2 a = point(from), b = point(from);
			now = point(from);
			list_->PathBezierCubicCurveTo(screen(a), screen(b), screen(now));
			break;
		}
		case 'Q': {
			const ImVec2 a = point(from);
			now = point(from);
			list_->PathBezierQuadraticCurveTo(screen(a), screen(now));
			break;
		}
		case 'Z':
			now = start;
			end(true);
			break;
		default: list_->PathClear(); return;
		}
	}
	if (!list_->_Path.empty())
		end(false);
}

void Canvas::path(std::string_view svg, const Place &place, uint32_t fill, float alpha)
{
	walk(svg, place, [&](bool) {
		// ImGui's fill wants the points clockwise.
		ImVector<ImVec2> &points = list_->_Path;
		float area = 0;
		for (int i = 0, last = points.Size - 1; i < points.Size; last = i++)
			area += points[last].x * points[i].y - points[i].x * points[last].y;
		if (area < 0)
			std::reverse(points.begin(), points.end());
		list_->PathFillConcave(rgba(fill, alpha));
	});
}

void Canvas::path_outline(std::string_view svg, const Place &place, uint32_t color, float thickness, float alpha)
{
	walk(svg, place, [&](bool closed) { list_->PathStroke(rgba(color, alpha), thickness * scale_, closed ? ImDrawFlags_Closed : 0); });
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

namespace {

// At the size it's drawn.
float width_at(Font font, float size, std::string_view text)
{
	std::string room;
	text = with_low_marks(text, room);
	// Always at one size, whose letters are only measured and never drawn.
	ImFont *const measured = font_of(font);
	measured->GetFontBaked(MEASURED)->LoadNoRenderOnLayout = true;
	return measured->CalcTextSizeA(MEASURED, FLT_MAX, 0, text.data(), text.data() + text.size()).x * size * LINE_OF_EM / MEASURED;
}

} // namespace

float Canvas::text_width(Font font, float size, std::string_view text) { return width_at(font, font == Font::Logos ? size : grown(size), text); }

float Canvas::text(Font font, float size, float x, float y, uint32_t color, std::string_view text, Align align, float max_width)
{
	std::string room, shortened;
	if (font != Font::Logos)
		size = grown(size);
	text = with_low_marks(text, room);
	float width = width_at(font, size, text);
	if (max_width > 0 && width > max_width) {
		const char *end = text.data();
		const float left_over = std::max(1.0f, max_width - width_at(font, size, ELLIPSIS));
		(void)font_of(font)->CalcTextSizeA(MEASURED, left_over * MEASURED / (size * LINE_OF_EM), 0, text.data(), text.data() + text.size(), &end);
		shortened.assign(text.data(), end);
		while (shortened.ends_with(' '))
			shortened.pop_back();
		text = shortened += ELLIPSIS;
		width = width_at(font, size, text);
	}
	const float left = align == Align::Left ? x : align == Align::Center ? x - width / 2 : x - width;
	// Whole pixels keep the letters sharp.
	ImVec2 position = at(left, y - size * LINE_OF_EM / 2);
	position = { std::round(position.x), std::round(position.y) };
	list_->AddText(font_of(font), size * LINE_OF_EM * scale_, position, rgba(color, 1), text.data(), text.data() + text.size());
	return width;
}

int Canvas::paragraph(Font font, float size, float x, float y, uint32_t color, std::string_view text, float width, int lines)
{
	int line = 0;
	for (; line < lines && !text.empty(); line++, y += grown(size) * 1.35f) {
		size_t end = text.size();
		if (line + 1 < lines && text_width(font, size, text) > width) {
			for (size_t space = text.find(' '), last = space;; last = space, space = text.find(' ', space + 1)) {
				if (space == std::string_view::npos || text_width(font, size, text.substr(0, space)) > width) {
					end = last;
					break;
				}
			}
		}
		end = std::min({ end, text.size(), text.find('\n') });
		this->text(font, size, x, y, color, text.substr(0, end), Align::Left, width);
		text = text.substr(std::min(text.size(), end + 1));
	}
	return line;
}

void Canvas::qr_code(const QrCode &code, float x, float y, float square, float radius)
{
	constexpr int BORDER = 4;
	const float side = static_cast<float>(code.size + 2 * BORDER) * square;
	fill({ x, y, side, side }, 0xFFFFFF, 1, radius);
	for (int row = 0; row < code.size; row++) {
		for (int column = 0; column < code.size; column++) {
			const int from = column;
			while (column < code.size && code.dark(column, row))
				column++;
			if (column > from)
				fill({ x + static_cast<float>(from + BORDER) * square, y + static_cast<float>(row + BORDER) * square, static_cast<float>(column - from) * square, square }, 0x000000);
		}
	}
}

int Canvas::mark() const { return list_->VtxBuffer.Size; }

void Canvas::enter(int mark, float alpha, float across, float size)
{
	const ImVec2 middle = at(640, 360);
	const float aside = across * scale_;
	const auto share = static_cast<uint32_t>(std::clamp(alpha, 0.0f, 1.0f) * 256);
	for (ImDrawVert *vertex = list_->VtxBuffer.Data + mark, *const end = list_->VtxBuffer.Data + list_->VtxBuffer.Size; vertex != end; vertex++) {
		vertex->pos.x = middle.x + (vertex->pos.x - middle.x) * size + aside;
		vertex->pos.y = middle.y + (vertex->pos.y - middle.y) * size;
		vertex->col = (vertex->col & ~IM_COL32_A_MASK) | ((vertex->col >> IM_COL32_A_SHIFT & 0xFF) * share >> 8) << IM_COL32_A_SHIFT;
	}
}

void Canvas::zoom(const Box &around, float size)
{
	zoomed_from_ = mark();
	zoom_middle_ = at(around.x + around.w / 2, around.y + around.h / 2);
	zoom_ = size;
}

void Canvas::unzoom()
{
	for (int i = zoomed_from_; zoom_ != 1 && i < list_->VtxBuffer.Size; i++) {
		ImVec2 &place = list_->VtxBuffer[i].pos;
		place = { zoom_middle_.x + (place.x - zoom_middle_.x) * zoom_, zoom_middle_.y + (place.y - zoom_middle_.y) * zoom_ };
	}
	zoom_ = 1;
}

void Canvas::clip(const Box &box)
{
	const auto closer = [this](ImVec2 place) {
		return zoom_ == 1 ? place : ImVec2(zoom_middle_.x + (place.x - zoom_middle_.x) * zoom_, zoom_middle_.y + (place.y - zoom_middle_.y) * zoom_);
	};
	list_->PushClipRect(closer(at(box.x, box.y)), closer(at(box.x + box.w, box.y + box.h)), true);
}

void Canvas::unclip() { list_->PopClipRect(); }

} // namespace x360
