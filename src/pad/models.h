// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string_view>

namespace x360 {

// The name of a controller by its USB numbers, the maker's in the high half: 0x35371093. Its maker's name if only that
// is known, else "USB".
std::string_view pad_name(uint32_t model);

} // namespace x360
