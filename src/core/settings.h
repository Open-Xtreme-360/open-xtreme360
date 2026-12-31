// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>

#include "core/library.h"

namespace x360 {

enum class Layout { Covers, Mosaic, Showcase, List };
enum class CoverSize { Small, Medium, Large };

// What each screen's options panel changes, kept in settings.json.
struct Settings {
	Layout layout = Layout::Covers;
	CoverSize size = CoverSize::Medium;
	SortOrder sort = SortOrder::Name;
	bool reversed = false;
	bool favorites_first = false;

	bool operator==(const Settings &) const = default;
};

// Never fails: a missing or invalid value keeps the default one.
Settings parse_settings(std::string_view json);
std::string write_settings(const Settings &settings);

} // namespace x360
