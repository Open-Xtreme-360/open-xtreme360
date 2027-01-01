// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/keyboard.h"

#include "core/navigation.h"

namespace x360 {

char Keyboard::letter(size_t key)
{
	constexpr char LETTERS[] = "abcdefghijklmnopqrstuvwxyz0123456789 ";
	return key <= SPACE ? LETTERS[key] : '\0';
}

char Keyboard::symbol(size_t key)
{
	constexpr char SYMBOLS[] = ".:/-_@?&=%#+~!$'()*,;[]{}<>\\|^`\"    ";
	static_assert(sizeof SYMBOLS == SPACE + 1);
	return SYMBOLS[key];
}

char Keyboard::key(size_t key) const
{
	constexpr size_t LETTERS = 26;
	if (set == Symbols && key < SPACE)
		return symbol(key);
	return static_cast<char>(letter(key) - (set == Capitals && key < LETTERS ? 32 : 0));
}

bool Keyboard::at_right_edge() const { return at == CLEAR || (at < SPACE && at % COLUMNS == COLUMNS - 1); }

void Keyboard::step(uint16_t direction)
{
	constexpr size_t BOTTOM = SPACE / COLUMNS; // the row of the wide keys
	const size_t column = at < SPACE ? at % COLUMNS : at == SPACE ? 1 : at == ERASE ? 3 : 5;
	if (direction & (BUTTON_LEFT | BUTTON_RIGHT)) {
		at = move_along(at, CLEAR + 1, direction, BUTTON_LEFT, BUTTON_RIGHT);
		return;
	}
	const size_t row = move_along(at < SPACE ? at / COLUMNS : BOTTOM, BOTTOM + 1, direction);
	at = row < BOTTOM ? row * COLUMNS + column : column < 3 ? SPACE : column < 5 ? ERASE : CLEAR;
}

void Keyboard::erase(std::string &text)
{
	while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80)
		text.pop_back();
	if (!text.empty())
		text.pop_back();
}

void Keyboard::press(std::string &text, size_t bytes_max) const
{
	if (at == ERASE)
		erase(text);
	else if (at == CLEAR)
		text.clear();
	else if (text.size() < bytes_max && (at != SPACE || (!text.empty() && text.back() != ' ')))
		text += key(at);
}

} // namespace x360
