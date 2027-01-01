// SPDX-License-Identifier: GPL-3.0-or-later
// An address as a QR code, for a phone to open what's long to type.
#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace x360 {

struct QrCode {
	static constexpr size_t BYTES_MAX = 134;
	int size = 0;                       // squares to a side, without the light border of 4 around; 0 if the text doesn't fit
	std::array<uint64_t, 41> rows = {}; // the first column in bit 0, 1 is dark

	bool dark(int x, int y) const { return rows[static_cast<size_t>(y)] >> x & 1; }
};
QrCode make_qr_code(std::string_view text);

} // namespace x360
