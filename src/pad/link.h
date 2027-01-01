// SPDX-License-Identifier: GPL-3.0-or-later
// What the launcher and the resident plugin say to each other, in the plugin's own memory: the launcher finds it by its
// magic once the plugin is loaded. Each field has one writer, named beside it. C, as the plugin is.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Raise it with any change to this file or to the plugin, so a newer launcher replaces the one that's loaded.
#define XTREMEPAD_VERSION 4u
#define XTREMEPAD_MAGIC "xtremepad link 1" // 16 characters, without the closing zero

enum {
	XTREMEPAD_PATH_BYTES = 256,
	XTREMEPAD_LAUNCHER_TITLE = 0x58333630,
	XTREMEPAD_OFFERS = 16,
};

// What the plugin is asked to do.
enum {
	// Lets wired controllers in Xbox 360 mode work without the original's authentication.
	XTREMEPAD_UNLOCK = 1,
};

enum {
	XTREMEPAD_STARTING = 0,
	XTREMEPAD_READY = 1,
	XTREMEPAD_UNSUPPORTED = 2, // not kernel 17559: it changes nothing
	XTREMEPAD_GONE = 3,        // put everything back and is about to unload
};

// Play time. The launcher arms it as it starts a game; what's played is counted until another title runs.
enum {
	XTREMEPAD_IDLE = 0,
	XTREMEPAD_ARMED = 1,
	XTREMEPAD_PLAYING = 2,
	XTREMEPAD_PLAYED = 3,
};

// A USB interface the console saw.
typedef struct {
	volatile uint32_t model; // the maker's number and the model's: 0x35371093
	volatile uint32_t kind;  // the interface's number, class, subclass and protocol
} XtremepadOffer;

typedef struct {
	char magic[16];
	uint32_t version;           // plugin
	volatile uint32_t state;    // plugin
	volatile uint32_t wanted;   // launcher: the features to have on
	volatile uint32_t active;   // plugin: those that are on
	volatile uint32_t refused;  // plugin: those this console's code didn't match
	volatile uint32_t seen[4];  // plugin: the code it found, for the launcher's log: the endpoint check, then the authentication
	volatile uint32_t quit;     // launcher: put everything back and unload
	volatile uint32_t hold;     // launcher: about to start another title, so begin nothing with the USB ports
	volatile uint32_t busy;     // plugin: in the middle of that, so another title has to wait
	volatile uint32_t parked;   // plugin: devices no driver took
	volatile uint32_t resets;   // plugin: times it asked for those to be offered again
	volatile uint32_t offered_count; // plugin: all since it loaded; offered keeps the last ones, by count
	XtremepadOffer offered[XTREMEPAD_OFFERS];
	volatile uint32_t offer;    // launcher: one more asks for those to be offered again
	volatile uint32_t beats;    // plugin: one more each second
	volatile uint32_t play_state;
	volatile uint32_t play_seconds;
	char game[XTREMEPAD_PATH_BYTES];      // launcher: the path of the game it starts
	char play_file[XTREMEPAD_PATH_BYTES]; // launcher: the device path of the file that keeps play time through a power cut
} XtremepadLink;

#ifdef __cplusplus
}
#endif
