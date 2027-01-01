// SPDX-License-Identifier: GPL-3.0-or-later
// Pictures kept as the console draws them. Making one from a JPEG takes most of a second; reading it back, a few
// milliseconds. They can always be made again, so anything odd about one just means that it's made again.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/picture.h"

namespace x360 {

using Levels = std::vector<std::vector<uint16_t>>;

// Stands for an image file as it is now, so that a picture made from another isn't taken for its own. 0 if there's none,
// or it's one of the empty files Aurora keeps where it has no picture.
uint64_t image_mark(const std::string &path);
// Empty if there's none. mark gets the one it was saved with.
Levels load_ready(const std::string &path, Art art, uint64_t &mark);
bool save_ready(const std::string &path, Art art, uint64_t mark, const Levels &levels);

} // namespace x360
