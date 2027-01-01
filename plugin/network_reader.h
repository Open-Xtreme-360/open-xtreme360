// SPDX-License-Identifier: GPL-3.0-or-later
// Reads a server's files for a game that asks for pieces of them, with some kept in memory and what comes next brought
// ahead. It knows nothing of the kernel, so that it runs on a PC too, where tests/test_network.cpp tries it.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "play/network_link.h"

#ifdef __cplusplus
extern "C" {
#endif

// Threads that bring things, each with its own connection, so that what the game waits for never waits for what's ahead.
enum { NETWORK_WORKERS = 3, NETWORK_BLOCK = 64 * 1024 };

// The list.
bool list_good(const void *list, uint32_t bytes);
const XtremenetEntry *list_entries(const void *list);
const char *list_name(const void *list, const XtremenetEntry *entry);
// By a path with either slash, without regard to capitals; empty is the root. Null if it isn't there.
const XtremenetEntry *list_find(const void *list, const XtremenetEntry *from, const char *path, uint32_t path_bytes);
// Its address within the server, written as addresses are. False if it doesn't fit.
bool list_address(const void *list, const XtremenetEntry *entry, char *address, uint32_t address_bytes);
// Whether a name goes with a pattern that may have * and ?.
bool name_matches(const char *pattern, uint32_t pattern_bytes, const char *name, uint32_t name_bytes);

// The reader. pool is memory for what's kept, a whole number of blocks.
void reader_start(XtremenetLink *link, const void *list, uint8_t *pool, uint32_t pool_bytes);
void reader_stop(void); // what's going on ends soon, without what it was for
// Whether all of it was in memory, and is now in buffer.
bool reader_try(const XtremenetEntry *entry, uint64_t offset, uint8_t *buffer, uint32_t bytes);
// Whether all of it was in memory or on the drive. By a thread of the game's: the console lets its own run only once a frame
// while a game does, so that each wait of theirs is 16 ms, and the drive answers in 1.
bool reader_drive(const XtremenetEntry *entry, uint64_t offset, uint8_t *buffer, uint32_t bytes);
// The game's threads are gone, and with them what they were reading.
void reader_game_gone(void);
// By one of the workers. It tries for a while if the network is gone. given_up is asked now and then.
bool reader_read(int worker, const XtremenetEntry *entry, uint64_t offset, uint8_t *buffer, uint32_t bytes, bool (*given_up)(void *), void *context);
// Brings a little of what the game will want next. False if there's nothing to bring.
bool reader_ahead(int worker);
// Writes a piece that came to the hard drive. By one thread alone. False if there's none to write.
bool reader_save(void);
// While the game is quiet, brings what it hasn't asked for yet, so that it's all on the hard drive one day.
bool reader_fill(int worker);
void reader_close(int worker); // its connection

// What the system under it gives.
void os_lock(void);
void os_unlock(void);
void os_changed(void);              // wakes whoever waits below
void os_wait_change(uint32_t milliseconds);
void os_sleep(uint32_t milliseconds);
uint32_t os_milliseconds(void);
void os_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
// Sockets that don't make one wait: negative is an error, and NET_LATER that it would have to.
enum { NET_LATER = -2, NET_ERROR = -1 };
int net_open(uint32_t address, uint32_t port); // it goes on connecting
bool net_ready(int connection, bool to_send, uint32_t milliseconds);
int net_send(int connection, const void *data, uint32_t bytes);
int net_receive(int connection, void *data, uint32_t bytes); // 0 once the other side closed
void net_close(int connection);

#ifdef __cplusplus
}
#endif
