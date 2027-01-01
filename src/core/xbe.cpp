// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/xbe.h"

namespace x360 {
namespace {

// That console's numbers are little-endian (Cxbx-Reloaded's Xbe.h).
uint32_t le32(Bytes data, size_t offset) { return __builtin_bswap32(be32(data, offset)); }

} // namespace

std::optional<uint32_t> read_xbe_title(Bytes data)
{
	constexpr uint32_t MAGIC_XBEH = 0x58424548;
	constexpr size_t BASE = 0x104, CERTIFICATE = 0x118, TITLE = 8;
	if (!has(data, 0, CERTIFICATE + 4) || be32(data, 0) != MAGIC_XBEH)
		return std::nullopt;
	const uint32_t at = le32(data, CERTIFICATE) - le32(data, BASE);
	if (!has(data, at, TITLE + 4))
		return std::nullopt;
	return le32(data, at + TITLE);
}

} // namespace x360
