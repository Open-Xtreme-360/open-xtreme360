// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/theme.h"

#include <algorithm>
#include <cJSON.h>
#include <cmath>
#include <cstdio>
#include <memory>

namespace x360 {
namespace {

constexpr size_t THEME_BYTES_MAX = 64 * 1024;
constexpr size_t NAME_BYTES_MAX = 64;
constexpr int RADIUS_MAX = 32;
constexpr int SHADOW_MAX = 100;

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

} // namespace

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
	return theme;
}

std::string write_theme(const Theme &theme)
{
	const Json json(cJSON_CreateObject());
	cJSON_AddNumberToObject(json.get(), "version", 1);
	cJSON_AddStringToObject(json.get(), "name", theme.name.c_str());
	add_color(json.get(), "accent", theme.accent);
	add_color(json.get(), "background_top", theme.background_top);
	add_color(json.get(), "background_bottom", theme.background_bottom);
	add_color(json.get(), "surface", theme.surface);
	cJSON_AddNumberToObject(json.get(), "corner_radius", theme.corner_radius);
	cJSON_AddNumberToObject(json.get(), "shadow", theme.shadow);
	const std::unique_ptr<char, void (*)(void *)> text(cJSON_Print(json.get()), cJSON_free);
	return text ? std::string(text.get()) + "\n" : std::string();
}

uint32_t text_color_on(uint32_t color)
{
	const double luminance = 0.2126 * linear(color >> 16 & 0xFF) + 0.7152 * linear(color >> 8 & 0xFF)
		+ 0.0722 * linear(color & 0xFF);
	// Where black and white have the same contrast (WCAG 2): sqrt(1.05 * 0.05) - 0.05.
	return luminance > 0.179 ? 0x000000 : 0xFFFFFF;
}

} // namespace x360
