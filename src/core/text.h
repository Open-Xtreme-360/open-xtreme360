// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>

namespace x360 {

// The text in lower case and without Latin accents, so that "Última" sorts under U and "ultima" finds it. As long as the
// original or shorter.
std::string fold_text(std::string_view text);

} // namespace x360
