// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>

#include "core/drive_health.h"

// Asks the console's hard drive how it is. It only reads, and waits for the disk. Nothing if there's none, it doesn't say or the
// kernel isn't the one this was written for; why tells which.
std::optional<x360::DriveHealth> read_drive_health(std::string *why = nullptr);
