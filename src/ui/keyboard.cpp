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

bool Keyboard::step(uint16_t direction)
{
	constexpr size_t COLUMNS = 6;
	const size_t column = at < SPACE ? at % COLUMNS : at == SPACE ? 1 : at == ERASE ? 3 : 5;
	const size_t row = at < SPACE ? at / COLUMNS : 6;
	switch (direction) {
	case BUTTON_UP:
		if (!row)
			return false;
		at = (row - 1) * COLUMNS + column;
		return true;
	case BUTTON_DOWN:
		if (row == 6)
			return false;
		at = row < 5 ? at + COLUMNS : column < 3 ? SPACE : column < 5 ? ERASE : CLEAR;
		return true;
	case BUTTON_LEFT:
		if (at == SPACE || column == 0)
			return false;
		at--;
		return true;
	case BUTTON_RIGHT:
		if (at == CLEAR || column == 5)
			return false;
		at++;
		return true;
	default: return false;
	}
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
