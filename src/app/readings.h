// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <vector>

#include "core/files.h"
#include "platform/xbox/console.h"
#include "ui/interface.h"

namespace x360 {

// What takes the disk's thread to find out.
struct Readings {
	std::vector<Drive> drives;
	std::optional<Heat> heat;
	std::optional<Memory> memory;
};

Readings read_console(bool internal_memory, bool system_partition);

} // namespace x360
