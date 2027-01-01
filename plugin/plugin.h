// SPDX-License-Identifier: GPL-3.0-or-later
// What the plugin's files share. It runs in the kernel's own process, with no C library, floating point or VMX.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pad/link.h"
#include "xsdk/kernel.h"
#include "xsdk/plugin.h"

extern XtremepadLink xtremepad_link;

// xboxkrnl.exe's or xam.xex's; null if it has no such export.
void *find_export(const char *module, uint32_t ordinal);
void sleep_ms(uint32_t milliseconds);

// playtime.c, once a second.
void playtime_tick(void);
