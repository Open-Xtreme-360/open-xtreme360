// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/text.h"

namespace x360 {

std::string fold_text(std::string_view text)
{
	// U+00C0 to U+00FF, which UTF-8 writes as C3 80 to C3 BF; a dot keeps the character as it is.
	constexpr char BASE[] = "aaaaaaaceeeeiiii.nooooo.ouuuuy..aaaaaaaceeeeiiii.nooooo.ouuuuy.y";
	std::string folded;
	for (size_t i = 0; i < text.size(); i++) {
		const auto c = static_cast<unsigned char>(text[i]);
		const auto next = static_cast<unsigned char>(i + 1 < text.size() ? text[i + 1] : 0);
		if (c == 0xC3 && next >= 0x80 && next <= 0xBF && BASE[next - 0x80] != '.') {
			folded += BASE[next - 0x80];
			i++;
		} else {
			folded += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : static_cast<char>(c);
		}
	}
	return folded;
}

} // namespace x360
