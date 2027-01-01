// SPDX-License-Identifier: GPL-3.0-or-later
// What the launcher and the resident plugin say to each other, in the plugin's own memory: the launcher finds it by its
// magic once the plugin is loaded. Each field has one writer, named beside it. C, as the plugin is.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Raise it with any change to this file or to the plugin, so a newer launcher replaces the one that's loaded.
#define XTREMEPAD_VERSION 5u
#define XTREMEPAD_MAGIC "xtremepad link 1" // 16 characters, without the closing zero

enum {
	XTREMEPAD_PATH_BYTES = 256,
	XTREMEPAD_LAUNCHER_TITLE = 0x58333630,
};

enum {
	XTREMEPAD_STARTING = 0,
	XTREMEPAD_READY = 1,
	XTREMEPAD_GONE = 3, // about to unload
};

// Play time. The launcher arms it as it starts a game; what's played is counted until another title runs.
enum {
	XTREMEPAD_IDLE = 0,
	XTREMEPAD_ARMED = 1,
	XTREMEPAD_PLAYING = 2,
	XTREMEPAD_PLAYED = 3,
};

typedef struct {
	char magic[16];
	uint32_t version;           // plugin
	volatile uint32_t state;    // plugin
	volatile uint32_t quit;     // launcher: unload
	volatile uint32_t beats;    // plugin: one more each second
	volatile uint32_t play_state;
	volatile uint32_t play_seconds;
	char game[XTREMEPAD_PATH_BYTES];      // launcher: the path of the game it starts
	char play_file[XTREMEPAD_PATH_BYTES]; // launcher: the device path of the file that keeps play time through a power cut
} XtremepadLink;

#ifdef __cplusplus
}
#endif
