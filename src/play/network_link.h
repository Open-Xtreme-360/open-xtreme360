// SPDX-License-Identifier: GPL-3.0-or-later
// What the launcher and the plug-in that plays games from a server say to each other (plugin/network.c), in the plug-in's
// own memory, and the list of files it's given. C, as the plug-in is.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Raise it with any change to this file or to the plug-in, so that a newer launcher replaces the one that's loaded.
#define XTREMENET_VERSION 2u
// With the version, as one that left may leave its name behind.
#define XTREMENET_DEVICE "\\Device\\Xtreme360Net1"

enum {
	XTREMENET_PATH_BYTES = 256,
	XTREMENET_HEADERS_BYTES = 512,
};

enum {
	XTREMENET_WAITING = 0,
	XTREMENET_MOUNTED = 1,
	XTREMENET_BAD_LIST = 2,
	XTREMENET_NO_MEMORY = 3,
	XTREMENET_NO_DEVICE = 4,
	XTREMENET_IN_USE = 5, // the game before has files open
};

typedef struct {
	char magic[16];           // "xtreme360 plugin", as in any resident plug-in, and so are the six below
	uint32_t format;          // 1
	volatile uint32_t state;
	volatile uint32_t quit;
	volatile uint32_t beats;
	volatile uint32_t hold;
	volatile uint32_t busy;
	uint32_t version;
	// The launcher's, before it asks.
	uint32_t address; // the server's, in network order
	uint32_t port;
	char folder[XTREMENET_PATH_BYTES];     // where the server's files begin, such as "/"
	char headers[XTREMENET_HEADERS_BYTES]; // those of every request, each with its line's end
	char list_file[XTREMENET_PATH_BYTES];  // device paths
	char log_file[XTREMENET_PATH_BYTES];
	char kept_folder[XTREMENET_PATH_BYTES]; // where what comes of this game stays, or empty to keep nothing
	uint32_t kept_most;                     // blocks
	volatile uint32_t asked;    // the launcher's: one more to mount what's above
	volatile uint32_t release;  // the launcher's: the game ended, so the memory can go
	volatile uint32_t answered; // the plug-in's: the number it answered
	volatile uint32_t result;
	// How it's going, since it was mounted.
	volatile uint32_t cache_kb, reads, read_kb, quick_reads, fetches, fetched_kb, fetch_ms, longest_ms, slow_reads, connections, failed_reads, drive_reads;
	volatile uint32_t kept; // blocks on the hard drive, of those in the list
} XtremenetLink;

// The list: this, the entries and then their names. Everything's in the order of the processor that reads it. The first
// entry is the root, and what's in a folder is together and in order, without regard to capitals.
#define XTREMENET_BLOCK 65536u
#define XTREMENET_LIST_MAGIC 0x584E4554u // "XNET"
typedef struct {
	uint32_t magic, count, names_bytes, blocks; // of 64 KB, in all files
} XtremenetList;

typedef struct {
	uint64_t bytes;
	uint32_t name;       // where it starts among the names
	uint32_t name_bytes;
	uint32_t parent;
	uint32_t first;      // a folder's first entry, or how many blocks the files before this one have
	uint32_t count;      // and how many it has
	uint32_t folder;     // whether it's one
} XtremenetEntry;

#ifdef __cplusplus
}
#endif
