// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, About: who makes it, and codes for a phone to send support.
#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/support.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {

void Interface::draw_credits(Canvas &canvas, const Status &status) const
{
	constexpr float FACE = 52, BESIDE_FACE = INSIDE + FACE + 14, BESIDE_WIDTH = INSIDE_WIDTH - FACE - 14;
	constexpr Box FACE_BOX = { INSIDE, 142, FACE, FACE };
	canvas.fill(FACE_BOX, raised(), 1, FACE / 2);
	if (status.author)
		canvas.image(FACE_BOX, *status.author, FACE / 2);
	canvas.text(Font::TextSemiBold, BODY, BESIDE_FACE, 155, INK, std::string(AUTHOR), Align::Left, BESIDE_WIDTH);
	canvas.text(Font::Text, NOTE, BESIDE_FACE, 182, DIM, texts_.get("credits_note"), Align::Left, BESIDE_WIDTH);

	struct Way {
		const char *logo, *name;
		uint32_t color; // the logo's own
		std::string_view first, second; // what the code holds, to be checked against what the phone read
		QrCode code;
	};
	constexpr std::string_view ADDRESS = BITCOIN.substr(BITCOIN.find(':') + 1), LINK = PAYPAL.substr(PAYPAL.find("paypal.com"));
	constexpr size_t LAST = LINK.rfind('/') + 1;
	static const Way WAYS[] = { { "A", "Bitcoin", 0xF7931A, ADDRESS.substr(0, 21), ADDRESS.substr(21), make_qr_code(BITCOIN) },
		{ "B", "Pix", 0x32BCAD, PIX_KEY.substr(0, 18), PIX_KEY.substr(18), make_qr_code(PIX) }, { "C", "PayPal", 0x4FA3F7, LINK.substr(0, LAST), LINK.substr(LAST), make_qr_code(PAYPAL) } };
	constexpr float GAP = 16, WIDE = (INSIDE_WIDTH - 2 * GAP) / 3, TOP = 234, SIDE = 222;
	for (size_t i = 0; i < std::size(WAYS); i++) {
		const Way &way = WAYS[i];
		const float middle = INSIDE + static_cast<float>(i) * (WIDE + GAP) + WIDE / 2;
		const float square = way.code.size + 8 <= 41 ? 6 : 4, side = static_cast<float>(way.code.size + 8) * square;
		// The same white for all, whatever each code's size.
		canvas.fill({ middle - SIDE / 2, TOP, SIDE, SIDE }, 0xFFFFFF, 1, std::min(small_radius(), 8.0f));
		canvas.qr_code(way.code, std::round((middle - side / 2) / 2) * 2, std::round((TOP + (SIDE - side) / 2) / 2) * 2, square, std::min(small_radius(), 8.0f));
		constexpr float LOGO = 19, NAME = HEAD, BESIDE = 9; // the logos are as high as a line of their size
		const float logo = Canvas::text_width(Font::Logos, LOGO, way.logo), left = middle - (logo + BESIDE + Canvas::text_width(Font::DisplayBold, NAME, way.name)) / 2;
		canvas.text(Font::Logos, LOGO, left, TOP + 254, way.color, way.logo);
		canvas.text(Font::DisplayBold, NAME, left + logo + BESIDE, TOP + 254, INK, way.name);
		canvas.text(Font::Text, NOTE, middle, TOP + 286, DIM, way.first, Align::Center, WIDE);
		canvas.text(Font::Text, NOTE, middle, TOP + 310, DIM, way.second, Align::Center, WIDE);
	}
}

} // namespace x360
