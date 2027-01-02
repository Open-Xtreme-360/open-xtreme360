// SPDX-License-Identifier: GPL-3.0-or-later
// The number that leaves kids mode. It keeps a child in, not someone with the files: those can just change them.
#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace x360 {

constexpr size_t PIN_DIGITS = 4;
// What's kept of it, so that it isn't read by chance in the settings. Different each time.
std::string lock_pin(std::string_view pin);
bool opens(std::string_view pin, std::string_view locked);
bool is_locked_pin(std::string_view text);

} // namespace x360
