// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string_view>

#define X360_ASSET(name) \
	extern "C" const char asset_##name[], asset_##name##_end[]; \
	inline std::string_view name() { return { asset_##name, static_cast<size_t>(asset_##name##_end - asset_##name) }; }

namespace x360::assets {

X360_ASSET(display_extra_bold)
X360_ASSET(display_bold)
X360_ASSET(text_regular)
X360_ASSET(text_semi_bold)
X360_ASSET(logos)
X360_ASSET(update_key)
X360_ASSET(certificates)
X360_ASSET(free_games)
X360_ASSET(lang_en)
X360_ASSET(lang_pt_br)
X360_ASSET(lang_es)

} // namespace x360::assets
