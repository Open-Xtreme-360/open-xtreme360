// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_cache.h"

#include "network_reader.h"

enum {
	FILE_BLOCKS = 16384, // 1 GB
	PENDING = 16,        // pieces whose places are written together
	INDEX_READ = 512,
};

typedef struct {
	uint32_t block, sum;
} Record;

// By block: where it is, from 1 on, or 0, and its sum.
typedef struct {
	uint32_t place, sum;
} Kept;

static Kept *kept;
static uint32_t blocks, most, used, count;
static uint32_t written; // records of the index
static Record pending[PENDING];
static uint32_t pending_count;
static uint32_t table[256];
static bool broken;

static uint32_t sum_of(const uint8_t *data, uint32_t bytes)
{
	uint32_t sum = 0xFFFFFFFF;
	for (uint32_t i = 0; i < bytes; i++)
		sum = table[(sum ^ data[i]) & 0xFF] ^ sum >> 8;
	return ~sum;
}

uint32_t cache_memory(uint32_t of_blocks) { return of_blocks * (uint32_t)sizeof(Kept); }

void cache_open(void *memory, uint32_t of_blocks, uint32_t at_most)
{
	for (uint32_t i = 0; i < 256; i++) {
		uint32_t value = i;
		for (int bit = 0; bit < 8; bit++)
			value = value >> 1 ^ (value & 1 ? 0xEDB88320 : 0);
		table[i] = value;
	}
	kept = memory;
	blocks = of_blocks;
	most = at_most;
	used = count = written = pending_count = 0;
	broken = false;
	for (uint32_t i = 0; i < blocks; i++)
		kept[i] = (Kept){ 0, 0 };
	// The pieces are in the index's own order. Its end is where it can't be read, or what's there isn't a record.
	static Record some[INDEX_READ];
	for (bool more = true; more;) {
		uint32_t got = INDEX_READ;
		while (got && !disk_read(0, written * (uint32_t)sizeof(Record), some, got * (uint32_t)sizeof(Record), false))
			got /= 2;
		more = got != 0;
		for (uint32_t i = 0; i < got && more; i++) {
			if (some[i].block >= blocks) {
				more = false;
				break;
			}
			count += kept[some[i].block].place == 0;
			kept[some[i].block] = (Kept){ ++used, some[i].sum };
			written++;
		}
	}
}

void cache_close(void)
{
	if (kept)
		cache_flush();
	kept = NULL;
	blocks = 0;
}

bool cache_is_open(void) { return kept != NULL; }
bool cache_full(void) { return !kept || broken || used >= most; }
bool cache_has(uint32_t block) { return kept && block < blocks && kept[block].place; }
uint32_t cache_count(void) { return count; }

bool cache_read(uint32_t block, uint8_t *to, bool by_game)
{
	os_lock(); // as another thread adds to it
	const Kept one = cache_has(block) ? kept[block] : (Kept){ 0, 0 };
	os_unlock();
	if (!one.place)
		return false;
	const uint32_t at = one.place - 1;
	if (disk_read(1 + at / FILE_BLOCKS, at % FILE_BLOCKS * NETWORK_BLOCK, to, NETWORK_BLOCK, by_game) && sum_of(to, NETWORK_BLOCK) == one.sum)
		return true;
	os_lock();
	if (kept && kept[block].place == one.place) {
		kept[block].place = 0;
		count--;
	}
	os_unlock();
	os_log("network: piece %u on the drive isn't good", (unsigned)block);
	return false;
}

void cache_flush(void)
{
	if (!pending_count || broken)
		return;
	if (disk_write(0, written * (uint32_t)sizeof(Record), pending, pending_count * (uint32_t)sizeof(Record)))
		written += pending_count;
	else
		broken = true;
	pending_count = 0;
}

bool cache_write(uint32_t block, const uint8_t *from, uint32_t bytes)
{
	if (cache_full() || block >= blocks || cache_has(block))
		return false;
	// A file's last piece is made whole, so that they're all the same size.
	static uint8_t whole[NETWORK_BLOCK] __attribute__((aligned(4096)));
	if (bytes < NETWORK_BLOCK) {
		for (uint32_t i = 0; i < NETWORK_BLOCK; i++)
			whole[i] = i < bytes ? from[i] : 0;
		from = whole;
	}
	const uint32_t place = used + 1, sum = sum_of(from, NETWORK_BLOCK);
	if (!disk_write(1 + used / FILE_BLOCKS, used % FILE_BLOCKS * NETWORK_BLOCK, from, NETWORK_BLOCK)) {
		broken = true; // it's played on without
		os_log("network: the drive can't be written");
		return false;
	}
	os_lock();
	used++;
	kept[block] = (Kept){ place, sum };
	count++;
	os_unlock();
	pending[pending_count++] = (Record){ block, sum };
	if (pending_count == PENDING)
		cache_flush();
	return true;
}
