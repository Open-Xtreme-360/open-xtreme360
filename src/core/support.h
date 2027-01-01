// SPDX-License-Identifier: GPL-3.0-or-later
// Who makes it, and where support goes. Here rather than with the texts, so that a translation can't change them.
#pragma once
#include <string_view>

namespace x360 {

inline constexpr std::string_view AUTHOR = "msntsroot";
// The profile's own on GitHub, as it is that day: none comes with the launcher.
inline constexpr std::string_view AUTHOR_PICTURE = "https://avatars.githubusercontent.com/u/343290022?s=96";
inline constexpr std::string_view BITCOIN = "bitcoin:BC1QP8ZTY39CFJZ2S42H2WKZ5LS2JX3ARF4KT4VUFN";
// A Pix code, as the Central Bank of Brazil's manual has it: for any amount, and it ends in what it sums to. The bank shows
// the key's owner, whatever its name here.
inline constexpr std::string_view PIX_KEY = "dfc107e6-b3ef-4144-b8f7-2bee7e774e0e";
inline constexpr std::string_view PIX = "00020126580014br.gov.bcb.pix0136dfc107e6-b3ef-4144-b8f7-2bee7e774e0e5204000053039865802BR5909XTREME3606006BRASIL62070503***6304E0D9";
inline constexpr std::string_view PROJECT = "https://github.com/Open-Xtreme-360"; // all of it, and its guides
inline constexpr std::string_view PAYPAL = "https://www.paypal.com/qrcodes/p2pqrc/KK7WMZJYRRJLG";

} // namespace x360
