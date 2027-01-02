// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/theme.h"

#include <algorithm>
#include <cJSON.h>
#include <cmath>
#include <cstdio>
#include <memory>
#include <tuple>

#include "core/file.h"
#include "core/files.h"
#include "core/kept_file.h"

namespace x360 {
namespace {

constexpr size_t THEME_BYTES_MAX = 64 * 1024;
constexpr size_t NAME_BYTES_MAX = 64;
constexpr int RADIUS_MAX = 32;
constexpr int SHADOW_MAX = 100;
constexpr int TRANSITION_MAX = 3, TRANSITION_SPEED_MAX = 2;

struct DeleteJson {
	void operator()(cJSON *json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, DeleteJson>;

void read_color(const cJSON *json, const char *key, uint32_t &color)
{
	const cJSON *const item = cJSON_GetObjectItemCaseSensitive(json, key);
	if (!cJSON_IsString(item))
		return;
	const std::string_view text = item->valuestring;
	if (text.size() != 7 || text[0] != '#')
		return;
	uint32_t value = 0;
	for (const char c : text.substr(1)) {
		uint32_t digit;
		if (c >= '0' && c <= '9')
			digit = static_cast<uint32_t>(c - '0');
		else if (c >= 'a' && c <= 'f')
			digit = static_cast<uint32_t>(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F')
			digit = static_cast<uint32_t>(c - 'A' + 10);
		else
			return;
		value = value << 4 | digit;
	}
	color = value;
}

void read_number(const cJSON *json, const char *key, int max, int &number)
{
	const cJSON *const item = cJSON_GetObjectItemCaseSensitive(json, key);
	if (cJSON_IsNumber(item) && std::isfinite(item->valuedouble))
		number = static_cast<int>(std::clamp(item->valuedouble, 0.0, static_cast<double>(max)));
}

void read_name(const cJSON *json, std::string &name)
{
	const cJSON *const item = cJSON_GetObjectItemCaseSensitive(json, "name");
	if (!cJSON_IsString(item) || !item->valuestring[0])
		return;
	std::string text = item->valuestring;
	if (text.size() > NAME_BYTES_MAX) {
		size_t end = NAME_BYTES_MAX;
		// Not in the middle of a UTF-8 character.
		while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
			end--;
		text.resize(end);
	}
	name = text;
}

void add_color(cJSON *json, const char *key, uint32_t color)
{
	char text[8];
	snprintf(text, sizeof text, "#%06X", static_cast<unsigned>(color & 0xFFFFFF));
	cJSON_AddStringToObject(json, key, text);
}

double linear(uint32_t channel)
{
	const double value = channel / 255.0;
	return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

double luminance(uint32_t color)
{
	return 0.2126 * linear(color >> 16 & 0xFF) + 0.7152 * linear(color >> 8 & 0xFF) + 0.0722 * linear(color & 0xFF);
}

uint32_t pack(float r, float g, float b)
{
	const auto channel = [](float value) { return static_cast<uint32_t>(std::lround(std::clamp(value, 0.0f, 255.0f))); };
	return channel(r) << 16 | channel(g) << 8 | channel(b);
}

uint32_t scale(uint32_t color, float by)
{
	return pack(static_cast<float>(color >> 16 & 0xFF) * by, static_cast<float>(color >> 8 & 0xFF) * by, static_cast<float>(color & 0xFF) * by);
}

uint32_t lift(uint32_t color, float by)
{
	const auto channel = [by](uint32_t value) { return static_cast<float>(value) + (255 - static_cast<float>(value)) * by; };
	return pack(channel(color >> 16 & 0xFF), channel(color >> 8 & 0xFF), channel(color & 0xFF));
}

} // namespace

uint32_t color_of(const Hsv &hsv)
{
	const auto channel = [&](float offset) {
		const float k = std::fmod(offset + hsv.hue / 60, 6.0f);
		return 255 * hsv.value * (1 - hsv.saturation * std::clamp(std::min(k, 4 - k), 0.0f, 1.0f));
	};
	return pack(channel(5), channel(3), channel(1));
}

Hsv hsv_of(uint32_t color)
{
	const float r = static_cast<float>(color >> 16 & 0xFF), g = static_cast<float>(color >> 8 & 0xFF), b = static_cast<float>(color & 0xFF);
	const float most = std::max({ r, g, b }), span = most - std::min({ r, g, b });
	Hsv hsv = { 0, most > 0 ? span / most : 0, most / 255 };
	if (span > 0)
		hsv.hue = 60 * (most == r ? std::fmod((g - b) / span + 6, 6.0f) : most == g ? (b - r) / span + 2 : (r - g) / span + 4);
	return hsv;
}

double contrast(uint32_t a, uint32_t b)
{
	const double x = luminance(a), y = luminance(b);
	return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

void set_background(Theme &theme, uint32_t color)
{
	// The lightest things text goes on: a mark on the surface, and the top of the background.
	constexpr double LIGHTEST = 0.074;
	while (std::max(luminance(lift(color, 0.16f)), luminance(scale(color, 1.45f))) > LIGHTEST)
		color = scale(color, 0.96f);
	theme.background_top = scale(color, 1.45f);
	theme.background_bottom = scale(color, 0.7f);
	theme.surface = lift(color, 0.075f);
}

bool same_look(const Theme &a, const Theme &b)
{
	const auto look = [](const Theme &one) {
		return std::tie(one.accent, one.background_top, one.background_bottom, one.surface, one.corner_radius, one.shadow, one.transition, one.transition_speed);
	};
	return look(a) == look(b);
}

Theme parse_theme(std::string_view text)
{
	Theme theme;
	if (text.size() > THEME_BYTES_MAX)
		return theme;
	const Json json(cJSON_ParseWithLength(text.data(), text.size()));
	if (!cJSON_IsObject(json.get()))
		return theme;
	read_name(json.get(), theme.name);
	read_color(json.get(), "accent", theme.accent);
	read_color(json.get(), "background_top", theme.background_top);
	read_color(json.get(), "background_bottom", theme.background_bottom);
	read_color(json.get(), "surface", theme.surface);
	read_number(json.get(), "corner_radius", RADIUS_MAX, theme.corner_radius);
	read_number(json.get(), "shadow", SHADOW_MAX, theme.shadow);
	read_number(json.get(), "transition", TRANSITION_MAX, theme.transition);
	read_number(json.get(), "transition_speed", TRANSITION_SPEED_MAX, theme.transition_speed);
	return theme;
}

const std::vector<ThemeFile> &own_themes()
{
	static const std::vector<ThemeFile> themes = [] {
		const auto make = [](const char *name, uint32_t accent, uint32_t background, int corner_radius, int shadow, int transition) {
			Theme theme = { .name = name, .accent = accent, .corner_radius = corner_radius, .shadow = shadow, .transition = transition };
			set_background(theme, background);
			return ThemeFile{ theme };
		};
		ThemeFile terminal = { { .name = "Terminal", .accent = 0x33FF66, .background_top = 0x000000, .background_bottom = 0x000000, .surface = 0x0A140D, .corner_radius = 0, .shadow = 0, .transition = 0 } };
		// Ubuntu and Zorin are a nod to two systems that brought many to Linux: only their colors.
		return std::vector<ThemeFile>{ {}, make("Zorin", 0x15A6F0, 0x17212B, 16, 40, 1), make("Ubuntu", 0xE95420, 0x300A24, 12, 40, 2), make("Lavender", 0xB79CFF, 0x241B3D, 26, 40, 1),
			make("Amber", 0xFFB000, 0x1C1405, 0, 0, 0), std::move(terminal) };
	}();
	return themes;
}

Theme safe_colors(Theme theme)
{
	constexpr float BLUES_FROM = 195, BLUES_TO = 245, FAINT = 0.12f;
	const Hsv accent = hsv_of(theme.accent);
	if (accent.saturation > FAINT && (accent.hue < BLUES_FROM || accent.hue > BLUES_TO))
		theme.accent = SAFE_BLUE;
	return theme;
}

Theme high_contrast(Theme theme)
{
	constexpr double ENOUGH = 7;
	theme.background_top = theme.background_bottom = 0x000000;
	theme.surface = 0x121212;
	Hsv accent = hsv_of(theme.accent);
	// Brighter first, and then paler, as a full blue isn't bright enough.
	while (contrast(theme.accent, theme.surface) < ENOUGH && (accent.value < 1 || accent.saturation > 0)) {
		if (accent.value < 1)
			accent.value = std::min(1.0f, accent.value + 0.05f);
		else
			accent.saturation = std::max(0.0f, accent.saturation - 0.05f);
		theme.accent = color_of(accent);
	}
	return theme;
}

Theme readable(Theme theme)
{
	constexpr double LIGHTEST = 0.08;
	if (std::max({ luminance(theme.background_top), luminance(theme.background_bottom), luminance(theme.surface) }) > LIGHTEST)
		set_background(theme, theme.surface);
	return theme;
}

std::vector<ThemeFile> read_themes(const std::string &folder)
{
	constexpr size_t FILES_MAX = 60;
	std::vector<ThemeFile> themes;
	for (const FileEntry &entry : list_entries(folder)) {
		if (entry.folder || !entry.name.ends_with(".json") || themes.size() == FILES_MAX)
			continue;
		const std::string path = join_path(folder, entry.name), text = load_file(path, THEME_BYTES_MAX);
		const Json json(cJSON_ParseWithLength(text.data(), text.size()));
		if (!cJSON_IsObject(json.get()))
			continue;
		Theme theme = readable(parse_theme(text));
		if (!cJSON_IsString(cJSON_GetObjectItemCaseSensitive(json.get(), "name")))
			theme.name = entry.name.substr(0, entry.name.size() - 5);
		themes.push_back({ theme, path });
	}
	std::sort(themes.begin(), themes.end(), [](const ThemeFile &a, const ThemeFile &b) { return a.theme.name < b.theme.name; });
	return themes;
}

std::string write_theme(const Theme &theme)
{
	const Json json(cJSON_CreateObject());
	cJSON_AddNumberToObject(json.get(), "version", KEPT_VERSION);
	cJSON_AddStringToObject(json.get(), "name", theme.name.c_str());
	add_color(json.get(), "accent", theme.accent);
	add_color(json.get(), "background_top", theme.background_top);
	add_color(json.get(), "background_bottom", theme.background_bottom);
	add_color(json.get(), "surface", theme.surface);
	cJSON_AddNumberToObject(json.get(), "corner_radius", theme.corner_radius);
	cJSON_AddNumberToObject(json.get(), "shadow", theme.shadow);
	cJSON_AddNumberToObject(json.get(), "transition", theme.transition);
	cJSON_AddNumberToObject(json.get(), "transition_speed", theme.transition_speed);
	const std::unique_ptr<char, void (*)(void *)> text(cJSON_Print(json.get()), cJSON_free);
	return text ? std::string(text.get()) + "\n" : std::string();
}

uint32_t text_color_on(uint32_t color)
{
	// Where black and white have the same contrast (WCAG 2): sqrt(1.05 * 0.05) - 0.05.
	return luminance(color) > 0.179 ? 0x000000 : 0xFFFFFF;
}

} // namespace x360
