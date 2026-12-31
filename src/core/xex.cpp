// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/xex.h"

namespace x360 {
namespace {

constexpr uint32_t MAGIC_XEX2 = 0x58455832;
constexpr uint32_t HEADER_EXECUTION_INFO = 0x00040006;
constexpr size_t COUNT_OFFSET = 0x14;
constexpr size_t ENTRIES_OFFSET = 0x18;
constexpr size_t ENTRY_BYTES = 8;
constexpr size_t EXECUTION_INFO_BYTES = 24;

} // namespace

std::optional<XexIdentity> read_xex_identity(Bytes data)
{
	if (!has(data, 0, ENTRIES_OFFSET) || be32(data, 0) != MAGIC_XEX2)
		return std::nullopt;
	const uint32_t count = be32(data, COUNT_OFFSET);
	size_t entry = ENTRIES_OFFSET;
	for (uint32_t i = 0; i < count && has(data, entry, ENTRY_BYTES); i++, entry += ENTRY_BYTES) {
		if (be32(data, entry) != HEADER_EXECUTION_INFO)
			continue;
		const size_t info = be32(data, entry + 4);
		if (!has(data, info, EXECUTION_INFO_BYTES))
			return std::nullopt;
		return XexIdentity{
			.title_id = be32(data, info + 12),
			.media_id = be32(data, info),
			.version = be32(data, info + 4),
			.disc = data[info + 18],
			.disc_count = data[info + 19],
		};
	}
	return std::nullopt;
}

} // namespace x360
