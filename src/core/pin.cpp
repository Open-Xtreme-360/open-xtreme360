// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/pin.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <unistd.h>

#include "services/updater.h"

namespace x360 {
namespace {

constexpr size_t SALT = 8, SUM = 64;

std::string sum_of(std::string_view pin, std::string_view salt) { return sha256(std::string(salt) + ":" + std::string(pin)); }

} // namespace

std::string lock_pin(std::string_view pin)
{
	uint32_t random = 0;
	(void)!getentropy(&random, sizeof random);
	char salt[SALT + 1];
	snprintf(salt, sizeof salt, "%08x", static_cast<unsigned>(random));
	return std::string(salt) + sum_of(pin, salt);
}

bool opens(std::string_view pin, std::string_view locked)
{
	return pin.size() == PIN_DIGITS && is_locked_pin(locked) && sum_of(pin, locked.substr(0, SALT)) == locked.substr(SALT);
}

bool is_locked_pin(std::string_view text)
{
	return text.size() == SALT + SUM && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

} // namespace x360
