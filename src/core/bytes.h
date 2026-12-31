// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace x360 {

using Bytes = std::span<const uint8_t>;

// Big-endian reads that work on any host. The caller checks the range with has().
inline bool has(Bytes data, size_t offset, size_t count)
{
	return offset <= data.size() && count <= data.size() - offset;
}

inline uint16_t be16(Bytes data, size_t offset)
{
	return static_cast<uint16_t>(data[offset] << 8 | data[offset + 1]);
}

inline uint32_t be32(Bytes data, size_t offset)
{
	return static_cast<uint32_t>(be16(data, offset)) << 16 | be16(data, offset + 2);
}

inline uint64_t be64(Bytes data, size_t offset)
{
	return static_cast<uint64_t>(be32(data, offset)) << 32 | be32(data, offset + 4);
}

} // namespace x360
