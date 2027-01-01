// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>

#include "core/bytes.h"

namespace x360 {

// How much of a .xbe, a game of the first Xbox, to read: its certificate comes right after the headers.
inline constexpr size_t XBE_HEADER_BYTES = 8 * 1024;

// The title's id, from the certificate; nothing if it isn't a .xbe, or is cut short.
std::optional<uint32_t> read_xbe_title(Bytes data);

} // namespace x360
