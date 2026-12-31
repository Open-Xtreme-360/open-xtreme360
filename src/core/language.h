// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace x360 {

// A file of lang/: each text by its key, in UTF-8.
using Language = std::map<std::string, std::string, std::less<>>;

// Empty if the file isn't valid. Values that aren't text, or are empty, are left out.
Language parse_language(std::string_view json);

// What a translation has wrong: no language_name, keys that English hasn't got, or other {0}, {1} than the English text.
std::vector<std::string> check_language(const Language &english, const Language &language);

// The texts on screen: the chosen language's, English where it lacks one, and the key itself where both do.
class Texts {
public:
	Texts(Language english, Language chosen) : english_(std::move(english)), chosen_(std::move(chosen)) {}

	// {0} becomes the first value, {1} the second, up to {9}.
	std::string get(std::string_view key, std::initializer_list<std::string_view> values = {}) const;

private:
	Language english_;
	Language chosen_;
};

} // namespace x360
