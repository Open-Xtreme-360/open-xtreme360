// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/language.h"

#include <cJSON.h>
#include <memory>
#include <set>

namespace x360 {
namespace {

constexpr size_t LANGUAGE_BYTES_MAX = 256 * 1024;

struct DeleteJson {
	void operator()(cJSON *json) const { cJSON_Delete(json); }
};

// Which value the text at i stands for, as {0} does, or -1.
int placeholder(std::string_view text, size_t i)
{
	const bool found = i + 2 < text.size() && text[i] == '{' && text[i + 1] >= '0' && text[i + 1] <= '9' && text[i + 2] == '}';
	return found ? text[i + 1] - '0' : -1;
}

std::set<int> placeholders(std::string_view text)
{
	std::set<int> found;
	for (size_t i = 0; i < text.size(); i++) {
		if (const int value = placeholder(text, i); value >= 0)
			found.insert(value);
	}
	return found;
}

} // namespace

Language parse_language(std::string_view text)
{
	Language language;
	if (text.size() > LANGUAGE_BYTES_MAX)
		return language;
	const std::unique_ptr<cJSON, DeleteJson> json(cJSON_ParseWithLength(text.data(), text.size()));
	if (!cJSON_IsObject(json.get()))
		return language;
	for (const cJSON *item = json->child; item; item = item->next) {
		if (cJSON_IsString(item) && item->valuestring[0])
			language[item->string] = item->valuestring;
	}
	return language;
}

std::vector<std::string> check_language(const Language &english, const Language &language)
{
	std::vector<std::string> problems;
	if (!language.contains("language_name"))
		problems.push_back("language_name is missing, or the file isn't valid JSON");
	for (const auto &[key, text] : language) {
		const auto original = english.find(key);
		if (original == english.end())
			problems.push_back(key + " isn't in en.json");
		else if (placeholders(text) != placeholders(original->second))
			problems.push_back(key + " must have the same {0}, {1} as in en.json");
	}
	return problems;
}

std::string Texts::get(std::string_view key, std::initializer_list<std::string_view> values) const
{
	std::string_view text = key;
	if (const auto chosen = chosen_.find(key); chosen != chosen_.end())
		text = chosen->second;
	else if (const auto english = english_.find(key); english != english_.end())
		text = english->second;
	std::string result;
	for (size_t i = 0; i < text.size(); i++) {
		const int value = placeholder(text, i);
		if (value >= 0 && static_cast<size_t>(value) < values.size()) {
			result += values.begin()[value];
			i += 2;
		} else {
			result += text[i];
		}
	}
	return result;
}

} // namespace x360
