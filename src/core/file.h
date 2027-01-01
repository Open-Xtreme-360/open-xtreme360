// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

namespace x360 {

// A file's size from stat()'s st_size. The console's is of 32 bits with a sign, and its files go up to 4 GB: those over 2 GB
// would be negative.
template <typename Size> constexpr uint64_t file_bytes(Size size) { return static_cast<std::make_unsigned_t<Size>>(size); }

// Goes to a place of an open file, which may be past the 2 GB that off_t reaches on the console.
bool seek_to(int file, uint64_t at);

// Empty if there's no file, or it's over the limit.
std::string load_file(const std::string &path, size_t bytes_max);
// How a file is read back, which a test replaces to stand for a failing memory.
using LoadFile = std::string (*)(const std::string &path, size_t bytes_max);

struct SaveResult {
	bool saved = false;
	bool damaged = false; // something came back other than it was written, even if a later try was good
	explicit operator bool() const { return saved; }
};

// Whole or not at all: the text goes to a file beside it, is read back, and only then takes its place. What came back
// wrong is tried again elsewhere and stays as path.bad0 and so on, which keeps its bad block from being used again.
SaveResult save_file(const std::string &path, std::string_view text, LoadFile read_back = load_file);

} // namespace x360
