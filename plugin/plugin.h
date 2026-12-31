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

// Writes one instruction and makes every processor see it.
void write_code(uint32_t *at, uint32_t instruction);

// unlock.c. Turning it on fails, changing nothing, unless the code there is the one it expects.
bool unlock_on(void);
void unlock_off(void);

// usb.c. Opening fails, changing nothing, on code it doesn't know. The plugin must stay loaded if closing fails.
bool usb_open(void);
bool usb_close(void);
void usb_tick(void); // once a second
void usb_offer_again(void); // soon, what no driver took

// playtime.c, once a second.
void playtime_tick(void);
