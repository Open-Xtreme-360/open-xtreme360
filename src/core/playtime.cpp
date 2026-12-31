// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/playtime.h"

#include <charconv>

namespace x360 {

std::optional<Played> parse_played(std::string_view text)
{
	Played played;
	const size_t line = text.find('\n');
	if (line == std::string_view::npos || !text.ends_with('\n') || line + 2 > text.size() - 1)
		return std::nullopt;
	const auto [end, error] = std::from_chars(text.data(), text.data() + line, played.seconds);
	if (error != std::errc() || end != text.data() + line)
		return std::nullopt;
	played.path = text.substr(line + 1, text.size() - line - 2);
	return played.path.contains('\n') ? std::nullopt : std::optional(played);
}

uint32_t minutes_played(uint32_t seconds) { return seconds / 60 + (seconds % 60 >= 30); }

} // namespace x360
