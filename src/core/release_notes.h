// SPDX-License-Identifier: GPL-3.0-or-later
// What a release on GitHub says is new, as the launcher shows it: a few plain lines.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace x360 {

inline constexpr size_t NOTES_MAX = 5;
// The first list of a release's text, in Markdown, without its marks and links: the one under "### Português" for a language
// called "Português (Brasil)", or the text's first if there's none for it. Each is a line to read at a glance: of a longer one, what's in bold at its start.
std::vector<std::string> release_notes(std::string_view markdown, std::string_view language_name);

} // namespace x360
