// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, Credits and support: who makes it, and codes for a phone to send support.
#include <algorithm>
#include <iterator>

#include "core/support.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {

void Interface::draw_credits(Canvas &canvas) const
{
	canvas.text(Font::DisplayExtraBold, 30, INSIDE, 161, INK, texts_.get("settings_credits"), Align::Left, INSIDE_WIDTH);
	canvas.text(Font::TextSemiBold, 20, INSIDE, 200, INK, texts_.get("credits_made", { std::string(AUTHOR) }), Align::Left, INSIDE_WIDTH);
	canvas.text(Font::Text, 18, INSIDE, 229, DIM, texts_.get("credits_note"), Align::Left, INSIDE_WIDTH);

	struct Way {
		const char *name;
		std::string_view text;
		QrCode code;
	};
	static const Way WAYS[] = { { "Bitcoin", BITCOIN, make_qr_code(BITCOIN) }, { "Pix", PIX, PIX.empty() ? QrCode() : make_qr_code(PIX) } };
	constexpr float GAP = 20, WIDE = (INSIDE_WIDTH - GAP) / 2, TOP = 254, SIDE = 222;
	for (size_t i = 0; i < std::size(WAYS); i++) {
		const Way &way = WAYS[i];
		const Box card = { INSIDE + static_cast<float>(i) * (WIDE + GAP), TOP, WIDE, 350 };
		canvas.fill(card, raised(), 1, radius());
		const float middle = card.x + card.w / 2;
		if (way.code.size) {
			const float square = way.code.size + 8 <= 41 ? 6 : 4, side = static_cast<float>(way.code.size + 8) * square;
			canvas.qr_code(way.code, middle - side / 2, card.y + 26 + (SIDE - side) / 2, square, std::min(small_radius(), 8.0f));
		} else {
			const Box place = { middle - SIDE / 2, card.y + 26, SIDE, SIDE };
			canvas.outline(place, DIM, std::min(small_radius(), 8.0f), 2, 0.5f);
			canvas.text(Font::Text, 20, middle, place.y + SIDE / 2, DIM, texts_.get("credits_soon"), Align::Center, SIDE - 24);
		}
		canvas.text(Font::DisplayBold, 21, middle, card.y + 282, INK, way.name, Align::Center, WIDE - 32);
		// The address alone, in two halves, to be checked against what the phone read.
		const std::string_view shown = way.text.substr(way.text.find(':') + 1), first = shown.substr(0, (shown.size() + 1) / 2);
		canvas.text(Font::Text, 16, middle, card.y + 309, DIM, first, Align::Center, WIDE - 32);
		canvas.text(Font::Text, 16, middle, card.y + 330, DIM, shown.substr(first.size()), Align::Center, WIDE - 32);
	}
}

} // namespace x360
