// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace x360 {

// The keys on the screen: six across, letters and digits, then space, erase and clear.
struct Keyboard {
	static constexpr size_t SPACE = 36, ERASE = 37, CLEAR = 38, COUNT = 39;

	size_t at = 0;
	bool symbols = false; // in place of the letters and digits, for an address

	static char letter(size_t key); // in small letters, 0 for the last two
	static char symbol(size_t key);
	char key(size_t key) const { return symbols && key < SPACE ? symbol(key) : letter(key); }
	// False if there's no key that way.
	bool step(uint16_t direction);
	// Types the key it's on into text, in UTF-8.
	void press(std::string &text, size_t bytes_max) const;
	static void erase(std::string &text);
};

} // namespace x360
