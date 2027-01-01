// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace x360 {

// The keys on the screen: six across, letters and digits, then space, erase and clear.
struct Keyboard {
	static constexpr size_t SPACE = 36, ERASE = 37, CLEAR = 38, COUNT = 39, COLUMNS = 6;

	size_t at = 0;
	enum Set : uint8_t { Small, Capitals, Symbols } set = Small; // an address may need them all

	static char letter(size_t key); // in small letters, 0 for the last two
	static char symbol(size_t key);
	char key(size_t key) const;
	void next_set() { set = set == Small ? Capitals : set == Capitals ? Symbols : Small; }
	bool at_right_edge() const;
	// Past the last key of a row comes the next row, and past the last of all, the first.
	void step(uint16_t direction);
	// Types the key it's on into text, in UTF-8.
	void press(std::string &text, size_t bytes_max) const;
	static void erase(std::string &text);
};

} // namespace x360
