// SPDX-License-Identifier: GPL-3.0-or-later
// What came of a game stays on the hard drive, so that it's brought once: each piece goes after the last, in files of up to
// 1 GB, and an index says which piece is where and what it sums to. A piece that isn't as it was written is brought again.
// It knows nothing of the kernel, as network_reader.c.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The bytes of memory it needs for a game of so many blocks.
uint32_t cache_memory(uint32_t blocks);
// Takes up what was kept. most is how many blocks may be there in all.
void cache_open(void *memory, uint32_t blocks, uint32_t most);
void cache_close(void);
bool cache_is_open(void);
bool cache_full(void);          // nothing more fits, or the drive can't be written
bool cache_has(uint32_t block);
uint32_t cache_count(void);
// A whole block, whatever its file's size. One that isn't good is forgotten. by_game says that the thread is the game's own.
bool cache_read(uint32_t block, uint8_t *to, bool by_game);
// bytes is less than a block for a file's last one. By one thread alone.
bool cache_write(uint32_t block, const uint8_t *from, uint32_t bytes);
void cache_flush(void); // the index

// What the system under it gives: the index is file 0, and the pieces are in those from 1 on, each made when it's first written.
bool disk_read(uint32_t file, uint32_t offset, void *to, uint32_t bytes, bool by_game);
bool disk_write(uint32_t file, uint32_t offset, const void *from, uint32_t bytes);

#ifdef __cplusplus
}
#endif
