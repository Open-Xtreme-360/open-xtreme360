// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_reader.h"

enum {
	SLOTS_MAX = 256,
	SPAN_BLOCKS = 4,        // brought at once for a read, so that nothing holds a connection for long
	AHEAD_BLOCKS = 12,      // and for what's ahead: the console's network hands over what came 60 times a second, so each
	                        // question costs at least that, and a long answer hides it
	STREAMS = 12,           // files read from start to end that are followed at once
	STREAM_LASTS_MS = 4000, // after which nothing more is brought for it
	HEAD_BYTES = 2048,
	ADDRESS_BYTES = 1024,
	CONNECT_MS = 4000,
	ANSWER_MS = 6000,
	GIVE_UP_MS = 60000, // a game takes a failed read for a dirty disc, so a router that restarts is waited for
	PAUSE_MS = 250,
	SLOW_MS = 200,
};

enum { EMPTY, COMING, HERE };

typedef struct {
	const XtremenetEntry *entry;
	uint32_t block;
	uint32_t used;
	uint32_t state;
} Slot;

typedef struct {
	const XtremenetEntry *entry;
	uint64_t next;
	uint32_t times; // in a row
	uint32_t at;    // when it was last read
} Stream;

typedef struct {
	int connection; // negative is none
	char head[HEAD_BYTES];
	uint32_t held, taken; // of head, what came after the answer's headers
	uint32_t brought_kb, busy_ms;
} Worker;

static XtremenetLink *link;
static const void *files;
static uint8_t *pool;
static uint32_t slot_count, clock_;
static Slot slots[SLOTS_MAX];
static Stream streams[STREAMS];
static Worker workers[NETWORK_WORKERS] = { { .connection = -1 }, { .connection = -1 }, { .connection = -1 } };
static volatile bool stopping;

static void copy(void *to, const void *from, uint32_t bytes) { __builtin_memcpy(to, from, bytes); }

static uint32_t smaller(uint64_t a, uint64_t b) { return (uint32_t)(a < b ? a : b); }

static char small(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

// The list.

const XtremenetEntry *list_entries(const void *list) { return (const XtremenetEntry *)((const XtremenetList *)list + 1); }

static const char *names_of(const void *list) { return (const char *)(list_entries(list) + ((const XtremenetList *)list)->count); }

const char *list_name(const void *list, const XtremenetEntry *entry) { return names_of(list) + entry->name; }

bool list_good(const void *list, uint32_t bytes)
{
	const XtremenetList *const head = list;
	if (bytes < sizeof *head || head->magic != XTREMENET_LIST_MAGIC || !head->count || head->count > bytes / sizeof(XtremenetEntry)
		|| head->names_bytes > bytes || sizeof *head + head->count * sizeof(XtremenetEntry) + head->names_bytes != bytes)
		return false;
	const XtremenetEntry *const entries = list_entries(list);
	for (uint32_t i = 0; i < head->count; i++) {
		const XtremenetEntry *const e = &entries[i];
		if (e->name > head->names_bytes || e->name_bytes > head->names_bytes - e->name || e->parent >= head->count || (i && e->parent >= i)
			|| (e->folder && (e->first > head->count || e->count > head->count - e->first)))
			return false;
	}
	return entries[0].folder != 0;
}

// As the list is sorted.
static int compare(const char *a, uint32_t a_bytes, const char *b, uint32_t b_bytes)
{
	for (uint32_t i = 0; i < a_bytes && i < b_bytes; i++) {
		const int difference = (unsigned char)small(a[i]) - (unsigned char)small(b[i]);
		if (difference)
			return difference;
	}
	return a_bytes < b_bytes ? -1 : a_bytes > b_bytes;
}

const XtremenetEntry *list_find(const void *list, const XtremenetEntry *from, const char *path, uint32_t path_bytes)
{
	const XtremenetEntry *const entries = list_entries(list), *at = from ? from : entries;
	for (uint32_t i = 0; i < path_bytes;) {
		uint32_t end = i;
		while (end < path_bytes && path[end] != '\\' && path[end] != '/')
			end++;
		if (end == i) {
			i++;
			continue;
		}
		if (!at->folder)
			return NULL;
		uint32_t low = at->first, high = at->first + at->count;
		const XtremenetEntry *found = NULL;
		while (low < high && !found) {
			const uint32_t middle = low + (high - low) / 2;
			const int order = compare(path + i, end - i, list_name(list, &entries[middle]), entries[middle].name_bytes);
			if (order < 0)
				high = middle;
			else if (order > 0)
				low = middle + 1;
			else
				found = &entries[middle];
		}
		if (!found)
			return NULL;
		at = found;
		i = end;
	}
	return at;
}

bool list_address(const void *list, const XtremenetEntry *entry, char *address, uint32_t address_bytes)
{
	static const char DIGITS[] = "0123456789ABCDEF";
	const XtremenetEntry *const entries = list_entries(list);
	// From the end back, as each entry only knows what it's in.
	uint32_t at = address_bytes;
	if (!at)
		return false;
	address[--at] = 0;
	for (; entry != entries; entry = &entries[entry->parent]) {
		const char *const name = list_name(list, entry);
		for (uint32_t i = entry->name_bytes; i--;) {
			const unsigned char c = (unsigned char)name[i];
			const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
			if (at < 4)
				return false;
			if (plain) {
				address[--at] = (char)c;
			} else {
				address[--at] = DIGITS[c & 15];
				address[--at] = DIGITS[c >> 4];
				address[--at] = '%';
			}
		}
		if (entry->parent)
			address[--at] = '/';
	}
	for (uint32_t i = 0; at + i < address_bytes; i++)
		address[i] = address[at + i];
	return true;
}

bool name_matches(const char *pattern, uint32_t pattern_bytes, const char *name, uint32_t name_bytes)
{
	uint32_t p = 0, n = 0, star = UINT32_MAX, star_n = 0;
	while (n < name_bytes) {
		if (p < pattern_bytes && pattern[p] == '*') {
			star = p++;
			star_n = n;
		} else if (p < pattern_bytes && (pattern[p] == '?' || small(pattern[p]) == small(name[n]))) {
			p++;
			n++;
		} else if (star != UINT32_MAX) {
			p = star + 1;
			n = ++star_n;
		} else {
			return false;
		}
	}
	while (p < pattern_bytes && pattern[p] == '*')
		p++;
	return p == pattern_bytes;
}

// The connection.

static uint32_t append(char *to, uint32_t at, uint32_t size, const char *text)
{
	while (*text && at < size)
		to[at++] = *text++;
	return at;
}

static uint32_t append_number(char *to, uint32_t at, uint32_t size, uint64_t number)
{
	char digits[20];
	uint32_t count = 0;
	do
		digits[count++] = (char)('0' + number % 10);
	while ((number /= 10) != 0);
	while (count && at < size)
		to[at++] = digits[--count];
	return at;
}

void reader_close(int worker)
{
	Worker *const w = &workers[worker];
	if (w->connection >= 0)
		net_close(w->connection);
	w->connection = -1;
	w->held = w->taken = 0;
}

static bool connect_to(Worker *w)
{
	if (w->connection >= 0)
		return true;
	w->held = w->taken = 0;
	w->connection = net_open(link->address, link->port);
	if (w->connection < 0)
		return false;
	if (!net_ready(w->connection, true, CONNECT_MS)) {
		net_close(w->connection);
		w->connection = -1;
		return false;
	}
	os_lock();
	link->connections++;
	os_unlock();
	return true;
}

static bool send_all(Worker *w, const char *data, uint32_t bytes)
{
	while (bytes && !stopping) {
		const int sent = net_send(w->connection, data, bytes);
		if (sent > 0) {
			data += sent;
			bytes -= (uint32_t)sent;
		} else if (sent != NET_LATER || !net_ready(w->connection, true, ANSWER_MS)) {
			return false;
		}
	}
	return !bytes;
}

// At least one byte, of what came with the headers first. 0 if the connection is no good.
static uint32_t receive(Worker *w, void *to, uint32_t bytes)
{
	if (w->taken < w->held) {
		const uint32_t taken = smaller(bytes, w->held - w->taken);
		copy(to, w->head + w->taken, taken);
		w->taken += taken;
		return taken;
	}
	while (!stopping) {
		const int came = net_receive(w->connection, to, bytes);
		if (came > 0)
			return (uint32_t)came;
		if (came != NET_LATER || !net_ready(w->connection, false, ANSWER_MS))
			return 0;
	}
	return 0;
}

// A header's value as a number, looked for without regard to capitals; UINT64_MAX if it isn't there. after is a character
// that comes before the number.
static uint64_t header_number(const char *head, uint32_t bytes, const char *name, char after)
{
	for (uint32_t i = 0; i + 1 < bytes; i++) {
		if (head[i] != '\n')
			continue;
		uint32_t at = i + 1, n = 0;
		while (name[n] && at < bytes && small(head[at]) == name[n])
			at++, n++;
		if (name[n])
			continue;
		while (after && at < bytes && head[at] != after && head[at] != '\r')
			at++;
		while (at < bytes && (head[at] == ' ' || (after && head[at] == after)))
			at++;
		uint64_t number = 0;
		bool any = false;
		for (; at < bytes && head[at] >= '0' && head[at] <= '9'; at++, any = true)
			number = number * 10 + (uint64_t)(head[at] - '0');
		return any ? number : UINT64_MAX;
	}
	return UINT64_MAX;
}

// Asks for a piece of a file and reads the answer's headers: what comes next are the bytes.
static bool ask(Worker *w, const XtremenetEntry *entry, uint64_t offset, uint32_t bytes)
{
	char request[ADDRESS_BYTES + XTREMENET_HEADERS_BYTES + XTREMENET_PATH_BYTES + 96], address[ADDRESS_BYTES];
	if (!list_address(files, entry, address, sizeof address))
		return false;
	uint32_t at = append(request, 0, sizeof request, "GET ");
	at = append(request, at, sizeof request, link->folder);
	at = append(request, at, sizeof request, address);
	at = append(request, at, sizeof request, " HTTP/1.1\r\n");
	at = append(request, at, sizeof request, link->headers);
	at = append(request, at, sizeof request, "Range: bytes=");
	at = append_number(request, at, sizeof request, offset);
	at = append(request, at, sizeof request, "-");
	at = append_number(request, at, sizeof request, offset + bytes - 1);
	at = append(request, at, sizeof request, "\r\n\r\n");
	if (at == sizeof request || !send_all(w, request, at))
		return false;
	w->held = w->taken = 0;
	uint32_t held = 0;
	for (;;) {
		if (held == HEAD_BYTES)
			return false;
		// Past what was held, so not through it.
		const uint32_t came = receive(w, w->head + held, HEAD_BYTES - held);
		if (!came)
			return false;
		const uint32_t from = held > 3 ? held - 3 : 0;
		held += came;
		for (uint32_t i = from; i + 3 < held; i++) {
			if (w->head[i] != '\r' || w->head[i + 1] != '\n' || w->head[i + 2] != '\r' || w->head[i + 3] != '\n')
				continue;
			const bool part = i > 12 && w->head[9] == '2' && w->head[10] == '0' && w->head[11] == '6';
			if (!part || header_number(w->head, i, "content-length:", 0) != bytes || header_number(w->head, i, "content-range:", 's') != offset) {
				os_log("network: the server answered %c%c%c", w->head[9], w->head[10], w->head[11]);
				return false;
			}
			w->taken = i + 4;
			w->held = held;
			return true;
		}
	}
}

// Brings part of a file into buffer, or into the slots if there's none. Each slot is told of as soon as it's whole. How many
// bytes came before something went wrong.
static uint32_t bring(Worker *w, const XtremenetEntry *entry, uint64_t offset, uint32_t bytes, uint8_t *buffer, Slot *const *into)
{
	const bool was_open = w->connection >= 0;
	const uint32_t started = os_milliseconds();
	if (!connect_to(w))
		return 0;
	if (!ask(w, entry, offset, bytes)) {
		reader_close((int)(w - workers));
		// A server may close a connection that was quiet for long.
		if (!was_open || stopping || !connect_to(w) || !ask(w, entry, offset, bytes)) {
			reader_close((int)(w - workers));
			return 0;
		}
	}
	uint32_t done = 0;
	while (done < bytes) {
		const uint32_t within = done % NETWORK_BLOCK, block = done / NETWORK_BLOCK;
		uint8_t *const to = buffer ? buffer + done : pool + (uint32_t)(into[block] - slots) * NETWORK_BLOCK + within;
		const uint32_t came = receive(w, to, buffer ? bytes - done : smaller(bytes - done, NETWORK_BLOCK - within));
		if (!came) {
			reader_close((int)(w - workers));
			break;
		}
		done += came;
		if (!buffer && (done % NETWORK_BLOCK == 0 || done == bytes)) {
			os_lock();
			into[block]->state = HERE;
			os_unlock();
			os_changed();
		}
	}
	const uint32_t took = os_milliseconds() - started;
	os_lock();
	link->fetches++;
	link->fetched_kb += done / 1024;
	link->fetch_ms += took;
	w->brought_kb += done / 1024;
	w->busy_ms += took;
	os_unlock();
	return done;
}

// What's kept. All under the lock.

static Slot *find_slot(const XtremenetEntry *entry, uint32_t block)
{
	for (uint32_t i = 0; i < slot_count; i++) {
		if (slots[i].state != EMPTY && slots[i].entry == entry && slots[i].block == block)
			return &slots[i];
	}
	return NULL;
}

// One to fill, in place of what was used the longest ago. Null if all are being filled.
static Slot *take_slot(const XtremenetEntry *entry, uint32_t block)
{
	Slot *oldest = NULL;
	for (uint32_t i = 0; i < slot_count; i++) {
		if (slots[i].state == EMPTY) {
			oldest = &slots[i];
			break;
		}
		if (slots[i].state == HERE && (!oldest || (int32_t)(slots[i].used - oldest->used) < 0))
			oldest = &slots[i];
	}
	if (oldest)
		*oldest = (Slot){ .entry = entry, .block = block, .used = ++clock_, .state = COMING };
	return oldest;
}

static uint32_t blocks_of(const XtremenetEntry *entry) { return (uint32_t)((entry->bytes + NETWORK_BLOCK - 1) / NETWORK_BLOCK); }

// Takes slots for up to count blocks in a row that aren't there, from one on.
static uint32_t take_row(const XtremenetEntry *entry, uint32_t block, uint32_t count, Slot **into)
{
	uint32_t taken = 0;
	while (taken < count && block + taken < blocks_of(entry) && !find_slot(entry, block + taken) && (into[taken] = take_slot(entry, block + taken)) != NULL)
		taken++;
	return taken;
}

static uint32_t row_bytes(const XtremenetEntry *entry, uint32_t block, uint32_t count)
{
	return smaller(entry->bytes - (uint64_t)block * NETWORK_BLOCK, (uint64_t)count * NETWORK_BLOCK);
}

// Those that didn't come are let go.
static void settle(Slot *const *into, uint32_t count)
{
	os_lock();
	for (uint32_t i = 0; i < count; i++) {
		if (into[i]->state == COMING)
			into[i]->state = EMPTY;
	}
	os_unlock();
	os_changed();
}

// Whether the game reads this file in order, which it's told of with each read.
static uint32_t follow(const XtremenetEntry *entry, uint64_t offset, uint32_t bytes)
{
	const uint32_t now = os_milliseconds();
	Stream *at = NULL, *oldest = &streams[0];
	for (int i = 0; i < STREAMS; i++) {
		Stream *const s = &streams[i];
		// It may skip a little, or ask for two pieces the other way around.
		if (s->entry == entry && offset + 2 * NETWORK_BLOCK >= s->next && offset <= s->next + 2 * NETWORK_BLOCK)
			at = s;
		if (!s->entry || (oldest->entry && (int32_t)(s->at - oldest->at) < 0))
			oldest = s;
	}
	if (!at) {
		at = oldest;
		*at = (Stream){ .entry = entry };
	}
	at->times++;
	at->at = now;
	if (offset + bytes > at->next)
		at->next = offset + bytes;
	return at->times;
}

void reader_start(XtremenetLink *to, const void *list, uint8_t *memory, uint32_t pool_bytes)
{
	link = to;
	files = list;
	pool = memory;
	slot_count = smaller(pool_bytes / NETWORK_BLOCK, SLOTS_MAX);
	for (uint32_t i = 0; i < SLOTS_MAX; i++)
		slots[i] = (Slot){ 0 };
	for (uint32_t i = 0; i < STREAMS; i++)
		streams[i] = (Stream){ 0 };
	for (uint32_t i = 0; i < NETWORK_WORKERS; i++)
		workers[i].brought_kb = workers[i].busy_ms = 0;
	stopping = false;
}

void reader_stop(void)
{
	stopping = true;
	os_changed();
	for (int i = 0; i < NETWORK_WORKERS; i++)
		os_log("network: worker %d brought %u MB in %u ms", i, (unsigned)(workers[i].brought_kb >> 10), (unsigned)workers[i].busy_ms);
}

// Copies what's kept from a place on, until something isn't.
static uint32_t copy_kept(const XtremenetEntry *entry, uint64_t offset, uint8_t *buffer, uint32_t bytes)
{
	uint32_t done = 0;
	while (done < bytes) {
		const uint64_t at = offset + done;
		Slot *const slot = find_slot(entry, (uint32_t)(at / NETWORK_BLOCK));
		if (!slot || slot->state != HERE)
			break;
		const uint32_t within = (uint32_t)(at % NETWORK_BLOCK), part = smaller(bytes - done, NETWORK_BLOCK - within);
		copy(buffer + done, pool + (uint32_t)(slot - slots) * NETWORK_BLOCK + within, part);
		slot->used = ++clock_;
		done += part;
	}
	return done;
}

bool reader_try(const XtremenetEntry *entry, uint64_t offset, uint8_t *buffer, uint32_t bytes)
{
	os_lock();
	bool all = true;
	for (uint64_t at = offset / NETWORK_BLOCK; all && at <= (offset + bytes - 1) / NETWORK_BLOCK; at++) {
		const Slot *const slot = find_slot(entry, (uint32_t)at);
		all = slot && slot->state == HERE;
	}
	if (all) {
		(void)copy_kept(entry, offset, buffer, bytes);
		(void)follow(entry, offset, bytes);
		link->reads++;
		link->quick_reads++;
		link->read_kb += bytes / 1024;
	}
	os_unlock();
	return all;
}

bool reader_read(int worker, const XtremenetEntry *entry, uint64_t offset, uint8_t *buffer, uint32_t bytes, bool (*given_up)(void *), void *context)
{
	const uint32_t started = os_milliseconds();
	uint32_t done = 0, moved = started;
	os_lock();
	const uint32_t times = follow(entry, offset, bytes);
	while (done < bytes) {
		const uint32_t kept = copy_kept(entry, offset + done, buffer + done, bytes - done);
		done += kept;
		if (kept)
			moved = os_milliseconds();
		if (done == bytes)
			break;
		if (stopping || (given_up && given_up(context)) || os_milliseconds() - moved > GIVE_UP_MS) {
			link->failed_reads++;
			os_unlock();
			return false;
		}
		const uint64_t at = offset + done;
		const uint32_t block = (uint32_t)(at / NETWORK_BLOCK);
		if (find_slot(entry, block)) {
			// The other worker is bringing it.
			os_unlock();
			os_wait_change(20);
			os_lock();
			continue;
		}
		// As much as isn't there or coming: much of it goes straight to where the game wants it.
		uint32_t alone = NETWORK_BLOCK - (uint32_t)(at % NETWORK_BLOCK);
		while (alone < bytes - done && !find_slot(entry, (uint32_t)((at + alone) / NETWORK_BLOCK)))
			alone += NETWORK_BLOCK;
		alone = smaller(alone, bytes - done);
		Slot *into[SPAN_BLOCKS];
		const uint32_t span = times > 1 ? SPAN_BLOCKS : 1;
		const uint32_t count = alone >= NETWORK_BLOCK ? 0 : take_row(entry, block, span, into);
		os_unlock();
		uint32_t came;
		if (count) {
			came = bring(&workers[worker], entry, (uint64_t)block * NETWORK_BLOCK, row_bytes(entry, block, count), NULL, into);
			settle(into, count);
		} else {
			came = bring(&workers[worker], entry, at, alone, buffer + done, NULL);
			done += came;
		}
		if (came)
			moved = os_milliseconds();
		else if (!stopping)
			os_sleep(PAUSE_MS);
		os_lock();
	}
	const uint32_t took = os_milliseconds() - started;
	link->reads++;
	link->read_kb += bytes / 1024;
	if (took > link->longest_ms)
		link->longest_ms = took;
	if (took > SLOW_MS)
		link->slow_reads++;
	os_unlock();
	return true;
}

bool reader_ahead(int worker)
{
	Slot *into[AHEAD_BLOCKS];
	uint32_t count = 0, block = 0;
	const XtremenetEntry *entry = NULL;
	os_lock();
	const uint32_t now = os_milliseconds();
	// The one read last, first. Half of what's kept is for what's ahead.
	uint32_t tried = 0;
	while (!count && !stopping) {
		int newest = -1;
		for (int i = 0; i < STREAMS; i++) {
			if (!(tried & 1u << i) && streams[i].entry && streams[i].times > 1 && now - streams[i].at < STREAM_LASTS_MS
				&& (newest < 0 || (int32_t)(streams[i].at - streams[newest].at) > 0))
				newest = i;
		}
		if (newest < 0)
			break;
		tried |= 1u << newest;
		const Stream *const s = &streams[newest];
		const uint32_t most = slot_count / 2, wanted = s->times < 4 ? SPAN_BLOCKS : s->times < 8 ? AHEAD_BLOCKS : most;
		entry = s->entry;
		for (uint32_t i = 0; i < smaller(wanted, most) && !count; i++) {
			block = (uint32_t)(s->next / NETWORK_BLOCK) + i;
			count = take_row(entry, block, smaller(AHEAD_BLOCKS, smaller(wanted, most) - i), into);
		}
	}
	os_unlock();
	if (!count)
		return false;
	const uint32_t came = bring(&workers[worker], entry, (uint64_t)block * NETWORK_BLOCK, row_bytes(entry, block, count), NULL, into);
	settle(into, count);
	return came != 0;
}
