// SPDX-License-Identifier: GPL-3.0-or-later
// Origin: https://github.com/xenosworks/xsdk (MIT)
// Plays games from a server: a device of the console's that only reads, whose files are the server's. The launcher loads it
// when such a game is started, and it stays for as long as the console is on, asleep but for then. What the kernel asks of a
// file system, and the layouts, are from xsdk's plugins/exfat (kernel_seam.md).
#include <stdarg.h>

#include "kernel_io.h"
#include "network_cache.h"
#include "network_reader.h"
#include "xsdk/plugin.h"

enum {
	LIST_BYTES_MAX = 4 * 1024 * 1024,
	POOL_BYTES_MAX = 6 * 1024 * 1024,
	POOL_BYTES_MIN = 1024 * 1024,
	// Left of the system's memory for the console itself: without enough, it freezes as one title gives way to another.
	SYSTEM_SPARE_KB = 3 * 1024,
	PAGE_BYTES = 4096,
	QUEUE = 256,
	SEARCHES = 32,
	PATTERN_BYTES = 64,
	SECTOR_BYTES = 512,
	CLUSTER_SECTORS = 32,
	DISK_FILES = 12, // the index, and 1 GB in each of the others
	SAVER = NETWORK_WORKERS,
	THREADS,
	PRIORITY = 16, // the most the kernel gives a thread of the system's
	STACK_BYTES = 64 * 1024,
	CREATE_SYSTEM_THREAD = 0x2,
	PENDING_RETURNED = 1,
	XNCALLER_SYSAPP = 2,
	WINSOCK_VERSION = 0x0202,
	WSAEWOULDBLOCK = 10035,
	FILE_NO_INTERMEDIATE_BUFFERING = 0x8,
	FILE_ATTRIBUTES = FILE_ATTRIBUTE_READONLY,
	FS_VOLUME_BYTES = 17,
	FS_SIZE_BYTES = 24,
	FS_DEVICE_BYTES = 8,
	FS_ATTRIBUTE_BYTES = 12,
};
static const NTSTATUS MEDIA_WRITE_PROTECTED = (NTSTATUS)0xC00000A2, CANCELLED = (NTSTATUS)0xC0000120;
static const uint64_t FILE_TIME = 129067776000000000; // 2010, as a file without a date puzzles some games
static const char FILE_SYSTEM[] = "FATX"; // what a game in a folder expects of a drive

__attribute__((aligned(16), section(".data"))) XtremenetLink xtremenet_link = {
	.magic = { 'x', 't', 'r', 'e', 'm', 'e', '3', '6', '0', ' ', 'p', 'l', 'u', 'g', 'i', 'n' },
	.format = 1,
	.version = XTREMENET_VERSION,
};
#define link xtremenet_link

typedef struct {
	bool used;
	uint32_t next;
	uint32_t pattern_bytes;
	char pattern[PATTERN_BYTES];
} Search;

static volatile uint32_t lock, lock_turn;
static KEVENT work[THREADS], change;
static DEVICE_OBJECT *device;
static void *list, *pool, *kept;
// To read and to write, as one that's shared makes one wait for the other, and to read by the game's threads, which
// have handles of their own that end with it.
static HANDLE disk[3][DISK_FILES];
enum { TO_READ, TO_WRITE, BY_GAME };
static Search searches[SEARCHES];
static IRP *queue[QUEUE]; // the reads that wait for a worker
static uint32_t queued_first, queued_count;
static uint32_t opens;
// Set as a game ends, with its threads frozen where they were, until another opens a file.
static volatile bool game_gone, game_known, game_cleared = true;
static volatile bool mounted, leaving;
static volatile uint32_t workers_running;
static volatile bool device_gone, ahead[THREADS];

// There's no C library here.
void *memcpy(void *restrict to, const void *restrict from, size_t bytes)
{
	uint8_t *a = to;
	const uint8_t *b = from;
	if ((((uintptr_t)a | (uintptr_t)b) & 7) == 0) {
		for (; bytes >= 32; bytes -= 32, a += 32, b += 32) {
			const uint64_t *const source = (const uint64_t *)b;
			uint64_t *const target = (uint64_t *)a;
			const uint64_t one = source[0], two = source[1], three = source[2], four = source[3];
			target[0] = one;
			target[1] = two;
			target[2] = three;
			target[3] = four;
		}
	}
	for (; bytes >= 4 && (((uintptr_t)a | (uintptr_t)b) & 3) == 0; bytes -= 4, a += 4, b += 4)
		*(uint32_t *)a = *(const uint32_t *)b;
	while (bytes--)
		*a++ = *b++;
	return to;
}

void *memset(void *to, int value, size_t bytes)
{
	for (uint8_t *at = to; bytes--;)
		*at++ = (uint8_t)value;
	return to;
}

static uint32_t address_of(const void *pointer) { return (uint32_t)(uintptr_t)pointer; }

static ANSI_STRING ansi(const char *text)
{
	uint16_t bytes = 0;
	while (text[bytes])
		bytes++;
	return (ANSI_STRING){ .length = bytes, .maximum_length = (uint16_t)(bytes + 1), .pointer = text };
}

// What the reader asks of the system.

// The console freezes a game's threads where they are when it ends, which may be in here, so a lock that's been held for
// long by the same one is taken from it.
void os_lock(void)
{
	enum { SPINS = 2000, STOLEN_MS = 3000 };
	KeEnterCriticalRegion();
	uint32_t turn = lock_turn, waited = 0;
	for (uint32_t spins = 0;; spins++) {
		if (!lock && __sync_bool_compare_and_swap(&lock, 0, 1))
			break;
		if (spins < SPINS)
			continue;
		const uint32_t before = os_milliseconds();
		os_sleep(1);
		waited += os_milliseconds() - before;
		if (turn != lock_turn) {
			turn = lock_turn;
			waited = 0;
		} else if (waited > STOLEN_MS) {
			break;
		}
	}
	lock_turn++;
	__sync_synchronize();
}

void os_unlock(void)
{
	__sync_synchronize();
	lock = 0;
	KeLeaveCriticalRegion();
}

static void event_init(KEVENT *event)
{
	*event = (KEVENT){ .type = 1 }; // one that lets one through
	event->wait_list.flink = event->wait_list.blink = address_of(&event->wait_list);
}

static void event_wait(KEVENT *event, uint32_t milliseconds)
{
	const int64_t time = -(int64_t)milliseconds * 10000;
	(void)KeWaitForSingleObject(event, 0, 0, 0, &time);
}

void os_changed(void) { (void)KeSetEvent(&change, 0, 0); }
void os_wait_change(uint32_t milliseconds) { event_wait(&change, milliseconds); }

void os_sleep(uint32_t milliseconds)
{
	const int64_t time = -(int64_t)milliseconds * 10000;
	(void)KeDelayExecutionThread(0, 0, &time);
}

uint32_t os_milliseconds(void)
{
	uint64_t time;
	KeQuerySystemTime(&time);
	return (uint32_t)(time / 10000);
}

static void print(char *to, uint32_t bytes, const char *format, ...)
{
	va_list values;
	va_start(values, format);
	(void)_vsnprintf(to, bytes - 1, format, values);
	va_end(values);
	to[bytes - 1] = 0;
}

void os_log(const char *format, ...)
{
	char line[256];
	va_list values;
	va_start(values, format);
	(void)_vsnprintf(line, sizeof line - 1, format, values);
	va_end(values);
	line[sizeof line - 1] = 0;
	xsdk_plugin_log("%s", line);
}

// What's left of the 32 MB that the console keeps for itself, where all that a plug-in takes comes from.
static uint32_t system_free_kb(void)
{
	MM_QUERY_STATISTICS_RESULT statistics = { .size = sizeof statistics };
	return NT_SUCCESS(MmQueryStatistics(&statistics)) ? statistics.system.available_pages * (PAGE_BYTES / 1024) : 0;
}

static bool network_start(void)
{
	static bool started;
	static uint8_t data[400];
	if (started)
		return true;
	// For plain connections at home, and with the most room for what arrives.
	const uint8_t params[13] = { sizeof params, 0x01, 8, 32, 64, 16 };
	const int32_t network = NetDll_XNetStartup(XNCALLER_SYSAPP, params), sockets = NetDll_WSAStartup(XNCALLER_SYSAPP, WINSOCK_VERSION, data);
	os_log("network: started, %d and %d", (int)network, (int)sockets);
	return started = sockets == 0;
}

int net_open(uint32_t address, uint32_t port)
{
	enum { INTERNET = 2, STREAM = 1, TCP = 6, SOCKET = 0xFFFF, NO_DELAY = 1, RECEIVE_ROOM = 0x1002, INSECURE = 0x5801, PLAIN = 0x5802 };
	const int32_t connection = NetDll_socket(XNCALLER_SYSAPP, INTERNET, STREAM, TCP);
	if (connection == -1)
		return NET_ERROR;
	const uint32_t on = 1, room = 128 * 1024;
	(void)NetDll_setsockopt(XNCALLER_SYSAPP, connection, SOCKET, INSECURE, &on, sizeof on);
	(void)NetDll_setsockopt(XNCALLER_SYSAPP, connection, SOCKET, PLAIN, &on, sizeof on);
	(void)NetDll_setsockopt(XNCALLER_SYSAPP, connection, SOCKET, RECEIVE_ROOM, &room, sizeof room);
	(void)NetDll_setsockopt(XNCALLER_SYSAPP, connection, TCP, NO_DELAY, &on, sizeof on);
	uint32_t later = 1;
	(void)NetDll_ioctlsocket(XNCALLER_SYSAPP, connection, 0x8004667E, &later);
	const struct {
		uint16_t family, port;
		uint32_t address, zero[2];
	} to = { INTERNET, (uint16_t)port, address, { 0, 0 } };
	if (NetDll_connect(XNCALLER_SYSAPP, connection, &to, sizeof to) != 0 && NetDll_WSAGetLastError() != WSAEWOULDBLOCK) {
		(void)NetDll_closesocket(XNCALLER_SYSAPP, connection);
		return NET_ERROR;
	}
	return connection;
}

bool net_ready(int connection, bool to_send, uint32_t milliseconds)
{
	WSA_FD_SET wanted = { .count = 1 }, failed = { .count = 1 };
	wanted.sockets[0] = failed.sockets[0] = connection;
	const WSA_TIMEVAL time = { (int32_t)(milliseconds / 1000), (int32_t)(milliseconds % 1000 * 1000) };
	const int32_t ready = NetDll_select(XNCALLER_SYSAPP, 0, to_send ? NULL : &wanted, to_send ? &wanted : NULL, &failed, &time);
	return ready > 0 && !failed.count && wanted.count;
}

int net_send(int connection, const void *data, uint32_t bytes)
{
	const int32_t sent = NetDll_send(XNCALLER_SYSAPP, connection, data, (int32_t)bytes, 0);
	return sent >= 0 ? sent : NetDll_WSAGetLastError() == WSAEWOULDBLOCK ? NET_LATER : NET_ERROR;
}

int net_receive(int connection, void *data, uint32_t bytes)
{
	const int32_t came = NetDll_recv(XNCALLER_SYSAPP, connection, data, (int32_t)bytes, 0);
	return came >= 0 ? came : NetDll_WSAGetLastError() == WSAEWOULDBLOCK ? NET_LATER : NET_ERROR;
}

void net_close(int connection) { (void)NetDll_closesocket(XNCALLER_SYSAPP, connection); }

// The device. A file's entry in the list is all that's kept of an open one, but for a folder that's being listed.

static NTSTATUS complete(IRP *irp, NTSTATUS status, uint32_t information)
{
	irp->io_status.status = status;
	irp->io_status.information = information;
	IoCompleteRequest(irp, 0);
	return status;
}

static NTSTATUS open_entry(IRP *irp, const XtremenetEntry **found)
{
	const IO_STACK_LOCATION *const sp = irp->current_stack_location;
	FILE_OBJECT *const fo = sp->file_object;
	const uint32_t disposition = sp->create.options >> 24, options = sp->create.options & 0xFFFFFF;
	const ANSI_STRING *const name = sp->create.remaining_name;
	const XtremenetEntry *const from = fo->related_file_object ? fo->related_file_object->fs_context : NULL;
	const XtremenetEntry *const entry = list_find(list, from, name ? name->pointer : "", name ? name->length : 0);
	if (!entry) {
		if (disposition != FILE_OPEN)
			return MEDIA_WRITE_PROTECTED;
		// Which of the two some games tell apart.
		uint32_t end = name->length;
		while (end && (name->pointer[end - 1] == '\\' || name->pointer[end - 1] == '/'))
			end--;
		while (end && name->pointer[end - 1] != '\\' && name->pointer[end - 1] != '/')
			end--;
		const XtremenetEntry *const folder = list_find(list, from, name->pointer, end);
		return folder && folder->folder ? STATUS_OBJECT_NAME_NOT_FOUND : STATUS_OBJECT_PATH_NOT_FOUND;
	}
	if (disposition == FILE_CREATE)
		return STATUS_OBJECT_NAME_COLLISION;
	if (disposition != FILE_OPEN && disposition != FILE_OPEN_IF)
		return MEDIA_WRITE_PROTECTED;
	if (options & FILE_DELETE_ON_CLOSE)
		return STATUS_CANNOT_DELETE;
	if (sp->create.desired_access & (FILE_WRITE_DATA | FILE_APPEND_DATA))
		return STATUS_ACCESS_DENIED;
	if (entry->folder && (options & FILE_NON_DIRECTORY_FILE))
		return STATUS_FILE_IS_A_DIRECTORY;
	if (!entry->folder && (options & FILE_DIRECTORY_FILE))
		return STATUS_NOT_A_DIRECTORY;
	*found = entry;
	return STATUS_SUCCESS;
}

static void on_game_end(void);
static void wake_workers(void);
static EX_TITLE_TERMINATE_REGISTRATION game_end = { .notification_routine = on_game_end };

// On a thread of the console's own. Left in the kernel's list, it would be there for a title it wasn't made for.
static void on_game_end(void)
{
	game_cleared = false;
	game_gone = true;
	if (__sync_bool_compare_and_swap(&game_known, true, false))
		ExRegisterTitleTerminateNotification(&game_end, 0);
	os_changed();
	wake_workers();
}

static NTSTATUS on_create(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	const IO_STACK_LOCATION *const sp = irp->current_stack_location;
	FILE_OBJECT *const fo = sp->file_object;
	const XtremenetEntry *entry = NULL;
	fo->fs_context = fo->fs_context2 = NULL;
	if (game_gone) {
		// What the one before left isn't written to anymore, as its reads of the drive take milliseconds.
		if (!game_cleared)
			reader_game_gone();
		game_cleared = true;
		game_gone = false;
	}
	if (__sync_bool_compare_and_swap(&game_known, false, true))
		ExRegisterTitleTerminateNotification(&game_end, 1);
	os_lock();
	NTSTATUS status = !mounted ? STATUS_NO_SUCH_DEVICE : sp->flags & SL_OPEN_TARGET_DIRECTORY ? MEDIA_WRITE_PROTECTED : open_entry(irp, &entry);
	if (NT_SUCCESS(status)) {
		// Nothing is ever written, so no one keeps another out. This says what the handle may do.
		SHARE_ACCESS share;
		IoSetShareAccess(sp->create.desired_access, sp->create.share_access, fo, &share);
		fo->fs_context = (void *)(uintptr_t)entry;
		opens++;
	}
	os_unlock();
	return complete(irp, status, NT_SUCCESS(status) ? FILE_OPENED : 0);
}

static void end_search(FILE_OBJECT *fo)
{
	Search *const search = fo->fs_context2;
	if (search)
		search->used = false;
	fo->fs_context2 = NULL;
}

static NTSTATUS on_cleanup(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	FILE_OBJECT *const fo = irp->current_stack_location->file_object;
	os_lock();
	end_search(fo);
	fo->flags |= FILE_OBJECT_CLOSED;
	os_unlock();
	return complete(irp, STATUS_SUCCESS, 0);
}

static NTSTATUS on_close(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	FILE_OBJECT *const fo = irp->current_stack_location->file_object;
	os_lock();
	if (fo->fs_context)
		opens--;
	fo->fs_context = NULL;
	os_unlock();
	return complete(irp, STATUS_SUCCESS, 0);
}

// How much of what's asked there is, and where: what's left to do with a read that goes well.
static NTSTATUS look_at_read(const IRP *irp, const XtremenetEntry **entry, uint64_t *offset, uint32_t *bytes)
{
	const IO_STACK_LOCATION *const sp = irp->current_stack_location;
	*entry = sp->file_object->fs_context;
	*offset = sp->read.byte_offset;
	*bytes = sp->read.length;
	if (sp->file_object->flags & FILE_OBJECT_CLOSED)
		return STATUS_FILE_CLOSED;
	if (!*entry || (*entry)->folder)
		return STATUS_INVALID_DEVICE_REQUEST;
	if (!*bytes)
		return STATUS_SUCCESS;
	if (*offset >= (*entry)->bytes)
		return STATUS_END_OF_FILE;
	if (*bytes > (*entry)->bytes - *offset)
		*bytes = (uint32_t)((*entry)->bytes - *offset);
	return STATUS_SUCCESS;
}

static NTSTATUS end_read(IRP *irp, uint64_t offset, uint32_t bytes)
{
	FILE_OBJECT *const fo = irp->current_stack_location->file_object;
	if (fo->flags & FILE_OBJECT_SYNCHRONOUS)
		fo->current_byte_offset = offset + bytes;
	return complete(irp, STATUS_SUCCESS, bytes);
}

static void wake_workers(void)
{
	for (int i = 0; i < NETWORK_WORKERS; i++)
		(void)KeSetEvent(&work[i], 0, 0);
}

// What's in memory at once, and the rest when it comes, so that the game goes on meanwhile if it can.
static NTSTATUS on_read(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	const XtremenetEntry *entry;
	uint64_t offset;
	uint32_t bytes;
	const NTSTATUS status = look_at_read(irp, &entry, &offset, &bytes);
	if (!NT_SUCCESS(status) || !bytes)
		return complete(irp, status, 0);
	if (reader_try(entry, offset, irp->user_buffer, bytes) || reader_drive(entry, offset, irp->user_buffer, bytes)) {
		(void)end_read(irp, offset, bytes);
		wake_workers(); // for what's ahead
		return STATUS_SUCCESS;
	}
	for (;;) {
		os_lock();
		if (leaving) {
			os_unlock();
			return complete(irp, STATUS_IO_DEVICE_ERROR, 0);
		}
		if (queued_count < QUEUE)
			break;
		os_unlock();
		os_sleep(1);
	}
	irp->current_stack_location->control |= PENDING_RETURNED;
	queue[(queued_first + queued_count++) % QUEUE] = irp;
	os_unlock();
	wake_workers();
	return STATUS_PENDING;
}

static NTSTATUS on_query_information(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	const IO_STACK_LOCATION *const sp = irp->current_stack_location;
	const FILE_OBJECT *const fo = sp->file_object;
	const XtremenetEntry *const entry = fo->fs_context;
	if (!entry)
		return complete(irp, STATUS_INVALID_PARAMETER, 0);
	switch (sp->information.information_class) {
	case FILE_INTERNAL_INFORMATION_CLASS: {
		const uint32_t words[2] = { address_of(device), address_of(entry) };
		memcpy(irp->user_buffer, words, sizeof words);
		return complete(irp, STATUS_SUCCESS, sizeof words);
	}
	case FILE_POSITION_INFORMATION_CLASS: {
		const uint64_t position = fo->current_byte_offset;
		memcpy(irp->user_buffer, &position, sizeof position);
		return complete(irp, STATUS_SUCCESS, sizeof position);
	}
	case FILE_NETWORK_OPEN_INFORMATION_CLASS: {
		const FILE_NETWORK_OPEN_INFORMATION information = {
			.creation_time = FILE_TIME,
			.last_access_time = FILE_TIME,
			.last_write_time = FILE_TIME,
			.change_time = FILE_TIME,
			.allocation_size = (entry->bytes + SECTOR_BYTES - 1) / SECTOR_BYTES * SECTOR_BYTES,
			.end_of_file = entry->bytes,
			.attributes = entry->folder ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTES,
		};
		memcpy(irp->user_buffer, &information, sizeof information);
		return complete(irp, STATUS_SUCCESS, sizeof information);
	}
	default: return complete(irp, STATUS_INVALID_PARAMETER, 0);
	}
}

static NTSTATUS on_set_information(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	const IO_STACK_LOCATION *const sp = irp->current_stack_location;
	if (sp->information.information_class != FILE_POSITION_INFORMATION_CLASS)
		return complete(irp, MEDIA_WRITE_PROTECTED, 0);
	uint64_t position;
	memcpy(&position, irp->user_buffer, sizeof position);
	sp->file_object->current_byte_offset = position;
	return complete(irp, STATUS_SUCCESS, 0);
}

static NTSTATUS on_query_volume(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	const IO_STACK_LOCATION *const sp = irp->current_stack_location;
	const uint32_t room = sp->information.length;
	uint8_t *const out = irp->user_buffer;
	switch (sp->information.information_class) {
	case FILE_FS_VOLUME_INFORMATION_CLASS:
		if (room < FS_VOLUME_BYTES)
			break;
		memset(out, 0, FS_VOLUME_BYTES);
		memcpy(out + 8, "XNET", 4);
		return complete(irp, STATUS_SUCCESS, FS_VOLUME_BYTES);
	case FILE_FS_SIZE_INFORMATION_CLASS: {
		if (room < FS_SIZE_BYTES)
			break;
		const FILE_FS_SIZE_INFORMATION size = { .total_allocation_units = 1024 * 1024, .available_allocation_units = 0, .sectors_per_allocation_unit = CLUSTER_SECTORS, .bytes_per_sector = SECTOR_BYTES };
		memcpy(out, &size, FS_SIZE_BYTES);
		return complete(irp, STATUS_SUCCESS, FS_SIZE_BYTES);
	}
	case FILE_FS_DEVICE_INFORMATION_CLASS: {
		if (room < FS_DEVICE_BYTES)
			break;
		const uint32_t words[2] = { DEVICE_TYPE_DISK, 0 };
		memcpy(out, words, sizeof words);
		return complete(irp, STATUS_SUCCESS, FS_DEVICE_BYTES);
	}
	case FILE_FS_ATTRIBUTE_INFORMATION_CLASS: {
		enum { NAME = sizeof FILE_SYSTEM - 1 };
		if (room < FS_ATTRIBUTE_BYTES + NAME)
			break;
		const uint32_t words[3] = { 0, 255, NAME };
		memcpy(out, words, sizeof words);
		memcpy(out + FS_ATTRIBUTE_BYTES, FILE_SYSTEM, NAME);
		return complete(irp, STATUS_SUCCESS, FS_ATTRIBUTE_BYTES + NAME);
	}
	default: return complete(irp, STATUS_INVALID_PARAMETER, 0);
	}
	return complete(irp, STATUS_BUFFER_TOO_SMALL, 0);
}

static NTSTATUS list_one(IRP *irp, uint32_t *information)
{
	const IO_STACK_LOCATION *const sp = irp->current_stack_location;
	FILE_OBJECT *const fo = sp->file_object;
	const XtremenetEntry *const folder = fo->fs_context;
	FILE_DIRECTORY_INFORMATION *const out = irp->user_buffer;
	const uint32_t room = sp->query_directory.length;
	if (!folder || !folder->folder)
		return STATUS_INVALID_PARAMETER;
	if (room < sizeof *out)
		return STATUS_BUFFER_TOO_SMALL;
	Search *search = fo->fs_context2;
	const bool first = !search;
	if (!search) {
		for (int i = 0; i < SEARCHES && !search; i++) {
			if (!searches[i].used)
				search = &searches[i];
		}
		if (!search)
			return STATUS_INSUFFICIENT_RESOURCES;
		memset(search, 0, sizeof *search);
		search->used = true;
		fo->fs_context2 = search;
	}
	if (first || sp->flags & SL_RESTART_SCAN) {
		const ANSI_STRING *const pattern = sp->query_directory.file_name;
		search->next = 0;
		search->pattern_bytes = 0;
		if (pattern && pattern->length && pattern->length <= PATTERN_BYTES) {
			memcpy(search->pattern, pattern->pointer, pattern->length);
			search->pattern_bytes = pattern->length;
		}
	}
	while (search->next < folder->count) {
		const XtremenetEntry *const entry = &list_entries(list)[folder->first + search->next++];
		const char *const name = list_name(list, entry);
		if (search->pattern_bytes && !name_matches(search->pattern, search->pattern_bytes, name, entry->name_bytes))
			continue;
		const uint32_t fits = (room - sizeof *out) & ~3u, copied = entry->name_bytes < fits ? entry->name_bytes : fits;
		out->next_entry_offset = 0;
		out->file_index = search->next - 1;
		out->creation_time = out->last_access_time = out->last_write_time = out->change_time = FILE_TIME;
		out->end_of_file = entry->bytes;
		out->allocation_size = (entry->bytes + SECTOR_BYTES - 1) / SECTOR_BYTES * SECTOR_BYTES;
		out->attributes = entry->folder ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTES;
		out->file_name_length = entry->name_bytes;
		memcpy(out->file_name, name, copied);
		*information = sizeof *out + copied;
		return copied < entry->name_bytes ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
	}
	return first ? STATUS_NO_SUCH_FILE : STATUS_NO_MORE_FILES;
}

static NTSTATUS on_list(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	uint32_t information = 0;
	os_lock();
	const NTSTATUS status = list_one(irp, &information);
	os_unlock();
	return complete(irp, status, information);
}

static NTSTATUS on_flush(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	return complete(irp, STATUS_SUCCESS, 0);
}

static NTSTATUS on_write(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	return complete(irp, MEDIA_WRITE_PROTECTED, 0);
}

static NTSTATUS on_other(DEVICE_OBJECT *unused, IRP *irp)
{
	(void)unused;
	return complete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

static void on_delete(DEVICE_OBJECT *gone)
{
	ObDereferenceObject(address_of(gone));
	device_gone = true;
}

static const DRIVER_OBJECT driver = {
	.delete_device = on_delete,
	.major_function = {
		[IRP_MJ_CREATE] = on_create,
		[IRP_MJ_CLOSE] = on_close,
		[IRP_MJ_READ] = on_read,
		[IRP_MJ_WRITE] = on_write,
		[IRP_MJ_QUERY_INFORMATION] = on_query_information,
		[IRP_MJ_SET_INFORMATION] = on_set_information,
		[IRP_MJ_FLUSH_BUFFERS] = on_flush,
		[IRP_MJ_QUERY_VOLUME_INFORMATION] = on_query_volume,
		[IRP_MJ_DIRECTORY_CONTROL] = on_list,
		[IRP_MJ_DEVICE_CONTROL] = on_other,
		[IRP_MJ_CLEANUP] = on_cleanup,
	},
};

// The workers.

static bool is_cancelled(void *irp) { return game_gone || ((const volatile IRP *)irp)->cancel != 0; }

static IRP *take_read(void)
{
	IRP *irp = NULL;
	os_lock();
	if (queued_count) {
		irp = queue[queued_first];
		queued_first = (queued_first + 1) % QUEUE;
		queued_count--;
	}
	os_unlock();
	return irp;
}

static void raise_priority(void)
{
	const uint8_t *region;
	__asm__ volatile("mr %0, 13" : "=r"(region));
	(void)KeSetBasePriorityThread((void *)(uintptr_t) * (const volatile uint32_t *)(region + 0x100), PRIORITY);
}

static uint32_t worker_main(void *context)
{
	const int number = (int)(uintptr_t)context;
	raise_priority();
	while (!leaving) {
		IRP *const irp = take_read();
		if (irp) {
			const XtremenetEntry *entry;
			uint64_t offset;
			uint32_t bytes;
			(void)look_at_read(irp, &entry, &offset, &bytes);
			if (reader_read(number, entry, offset, irp->user_buffer, bytes, is_cancelled, irp))
				(void)end_read(irp, offset, bytes);
			else
				(void)complete(irp, is_cancelled(irp) ? CANCELLED : STATUS_IO_DEVICE_ERROR, 0);
			continue;
		}
		// All but the first, so that there's always one for what the game waits for.
		if (number) {
			os_lock();
			ahead[number] = mounted;
			os_unlock();
			const bool brought = ahead[number] && (reader_ahead(number) || (number == NETWORK_WORKERS - 1 && reader_fill(number)));
			ahead[number] = false;
			if (brought)
				continue;
		}
		if (!mounted)
			reader_close(number);
		event_wait(&work[number], mounted ? 50 : 1000);
	}
	reader_close(number);
	os_lock();
	workers_running--;
	os_unlock();
	ExTerminateThread(0);
	return 0;
}

// At the priority threads begin with, as no one waits for it.
static uint32_t saver_main(void *unused)
{
	(void)unused;
	while (!leaving) {
		os_lock();
		ahead[SAVER] = mounted;
		os_unlock();
		const bool saved = ahead[SAVER] && reader_save();
		ahead[SAVER] = false;
		if (!saved)
			event_wait(&work[SAVER], 100);
	}
	os_lock();
	workers_running--;
	os_unlock();
	ExTerminateThread(0);
	return 0;
}

static bool start_workers(void)
{
	static const uint8_t HARDWARE_THREADS[THREADS] = { 5, 3, 4, 3 }; // one on the first core never ran
	while (workers_running < THREADS) {
		HANDLE thread;
		uint32_t id;
		const uint32_t flags = CREATE_SYSTEM_THREAD | (1u << HARDWARE_THREADS[workers_running]) << 24;
		const NTSTATUS status = ExCreateThread(&thread, STACK_BYTES, &id, NULL, workers_running == SAVER ? (void *)saver_main : (void *)worker_main, (void *)(uintptr_t)workers_running, flags);
		if (!NT_SUCCESS(status)) {
			os_log("network: worker %u: 0x%08X", (unsigned)workers_running, (unsigned)status);
			return false;
		}
		(void)NtClose(thread);
		os_lock();
		workers_running++;
		os_unlock();
	}
	return true;
}

// What's kept on the hard drive.

static HANDLE disk_file(uint32_t file, int how)
{
	const bool to_write = how == TO_WRITE;
	if (file >= DISK_FILES)
		return 0;
	HANDLE *const handle = &disk[how][file];
	if (*handle)
		return *handle;
	char path[XTREMENET_PATH_BYTES + 8];
	print(path, sizeof path, "%s\\%u", link.kept_folder, (unsigned)file);
	const ANSI_STRING name = ansi(path);
	const OBJECT_ATTRIBUTES attributes = { .name = &name };
	IO_STATUS_BLOCK io_status;
	HANDLE opened;
	// The pieces go straight to the drive, past the system's own small cache.
	if (!NT_SUCCESS(NtCreateFile(&opened, (to_write ? GENERIC_WRITE : GENERIC_READ) | SYNCHRONIZE, &attributes, &io_status, NULL, FILE_ATTRIBUTE_NORMAL,
			FILE_SHARE_READ | FILE_SHARE_WRITE, to_write ? FILE_OPEN_IF : FILE_OPEN,
			FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | (file ? FILE_NO_INTERMEDIATE_BUFFERING : 0))))
		return 0;
	os_lock();
	const bool first = !*handle;
	if (first)
		*handle = opened;
	os_unlock();
	if (!first)
		(void)NtClose(opened);
	return *handle;
}

bool disk_read(uint32_t file, uint32_t offset, void *to, uint32_t bytes, bool by_game)
{
	const int how = by_game ? BY_GAME : TO_READ;
	const uint64_t at = offset;
	IO_STATUS_BLOCK io_status = { 0 };
	for (int i = 0; i < 2; i++) {
		const HANDLE handle = disk_file(file, how);
		const NTSTATUS status = handle ? NtReadFile(handle, 0, NULL, NULL, &io_status, to, bytes, &at) : STATUS_NO_SUCH_FILE;
		if (status != STATUS_INVALID_HANDLE)
			return NT_SUCCESS(status) && io_status.information == bytes;
		disk[how][file] = 0; // another title's, which went with it
	}
	return false;
}

bool disk_write(uint32_t file, uint32_t offset, const void *from, uint32_t bytes)
{
	const HANDLE handle = disk_file(file, TO_WRITE);
	const uint64_t at = offset;
	IO_STATUS_BLOCK io_status = { 0 };
	return handle && NT_SUCCESS(NtWriteFile(handle, 0, NULL, NULL, &io_status, from, bytes, &at)) && io_status.information == bytes;
}

static void close_disk(void)
{
	for (int i = 0; i < DISK_FILES; i++)
		disk[BY_GAME][i] = 0; // closed as the game ended
	for (int i = 0; i < 2 * DISK_FILES; i++) {
		HANDLE *const handle = &disk[i / DISK_FILES][i % DISK_FILES];
		if (*handle)
			(void)NtClose(*handle);
		*handle = 0;
	}
}

// What the launcher asks.

static void *allocate(uint32_t bytes) { return MmAllocatePhysicalMemoryEx(0, (bytes + PAGE_BYTES - 1) & ~(PAGE_BYTES - 1u), PAGE_READWRITE, 0, 0xFFFFFFFF, PAGE_BYTES); }

static void *read_list(uint32_t *bytes)
{
	const ANSI_STRING name = ansi(link.list_file);
	const OBJECT_ATTRIBUTES attributes = { .name = &name };
	IO_STATUS_BLOCK io_status;
	HANDLE file;
	if (!NT_SUCCESS(NtCreateFile(&file, GENERIC_READ | SYNCHRONIZE, &attributes, &io_status, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OPEN,
			FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE)))
		return NULL;
	FILE_NETWORK_OPEN_INFORMATION information;
	void *memory = NULL;
	if (NT_SUCCESS(NtQueryInformationFile(file, &io_status, &information, sizeof information, FILE_NETWORK_OPEN_INFORMATION_CLASS))
		&& information.end_of_file && information.end_of_file <= LIST_BYTES_MAX && (memory = allocate((uint32_t)information.end_of_file)) != NULL) {
		*bytes = (uint32_t)information.end_of_file;
		const uint64_t start = 0;
		if (!NT_SUCCESS(NtReadFile(file, 0, NULL, NULL, &io_status, memory, *bytes, &start)) || !list_good(memory, *bytes)) {
			MmFreePhysicalMemory(0, memory);
			memory = NULL;
		}
	}
	(void)NtClose(file);
	return memory;
}

static void give_memory_back(void)
{
	if (pool)
		MmFreePhysicalMemory(0, pool);
	if (list)
		MmFreePhysicalMemory(0, list);
	if (kept)
		MmFreePhysicalMemory(0, kept);
	pool = list = kept = NULL;
}

// False while the game still has files open.
static bool unmount(void)
{
	os_lock();
	const bool idle = !opens && !queued_count;
	if (idle)
		mounted = false;
	os_unlock();
	if (!idle)
		return false;
	if (pool) {
		// Until what was being brought ahead is over.
		reader_stop();
		for (int i = 0; i < THREADS; i++) {
			while (ahead[i])
				os_sleep(10);
		}
		// The last that came.
		while (reader_save())
			;
		cache_close();
		close_disk();
		os_log("network: %u on the drive of %u pieces, %u read from there", (unsigned)link.kept, (unsigned)((const XtremenetList *)list)->blocks, (unsigned)link.drive_reads);
		os_log("network: %u reads of %u MB, %u from memory; %u fetches of %u MB in %u ms; longest %u ms, %u slow, %u failed, %u connections", (unsigned)link.reads,
			(unsigned)(link.read_kb >> 10), (unsigned)link.quick_reads, (unsigned)link.fetches, (unsigned)(link.fetched_kb >> 10), (unsigned)link.fetch_ms,
			(unsigned)link.longest_ms, (unsigned)link.slow_reads, (unsigned)link.failed_reads, (unsigned)link.connections);
	}
	give_memory_back();
	return true;
}

// As much as leaves enough for the console.
static uint32_t pool_room(void)
{
	const uint32_t free = system_free_kb(), room = free > SYSTEM_SPARE_KB ? (free - SYSTEM_SPARE_KB) * 1024 : 0;
	return (room < POOL_BYTES_MAX ? room : POOL_BYTES_MAX) / NETWORK_BLOCK * NETWORK_BLOCK;
}

static bool make_device(void)
{
	const ANSI_STRING name = ansi(XTREMENET_DEVICE);
	const NTSTATUS created = device ? STATUS_SUCCESS : IoCreateDevice(&driver, 8, &name, DEVICE_TYPE_VOLUME, 0, (void **)&device);
	if (!NT_SUCCESS(created)) {
		os_log("network: device 0x%08X", (unsigned)created);
		device = NULL;
		return false;
	}
	device->sector_size = SECTOR_BYTES;
	// A game that ends takes its memory with it, but not what's still being read into.
	device->flags = (device->flags | DEVICE_FLAG_LOCK_PAGES) & ~(uint32_t)DEVICE_FLAG_NOT_READY;
	return true;
}

// The memory for what it can't do without first, and the buffers from what's left.
static uint32_t prepare(void)
{
	uint32_t list_bytes = 0;
	if (!network_start() || !make_device())
		return XTREMENET_NO_DEVICE;
	if (!(list = read_list(&list_bytes)))
		return XTREMENET_BAD_LIST;
	if (!start_workers())
		return XTREMENET_NO_MEMORY;
	const uint32_t blocks = ((const XtremenetList *)list)->blocks;
	if (link.kept_folder[0] && blocks && system_free_kb() > SYSTEM_SPARE_KB + (cache_memory(blocks) + POOL_BYTES_MIN) / 1024)
		kept = allocate(cache_memory(blocks));
	const uint32_t pool_bytes = pool_room();
	if (pool_bytes < POOL_BYTES_MIN || !(pool = allocate(pool_bytes)))
		return XTREMENET_NO_MEMORY;
	link.cache_kb = pool_bytes / 1024;
	link.reads = link.read_kb = link.quick_reads = link.fetches = link.fetched_kb = link.fetch_ms = link.longest_ms = link.slow_reads = link.connections = link.failed_reads = 0;
	link.drive_reads = link.kept = 0;
	if (kept) {
		cache_open(kept, blocks, link.kept_most);
		link.kept = cache_count();
	}
	reader_start(&link, list, pool, pool_bytes);
	return XTREMENET_MOUNTED;
}

static uint32_t mount(void)
{
	if (!unmount())
		return XTREMENET_IN_USE;
	xsdk_plugin_log_open(link.log_file);
	const unsigned before = system_free_kb();
	const uint32_t result = prepare();
	os_log("network: the system had %u KB free, and has %u; %u KB of buffers, %s", before, (unsigned)system_free_kb(), pool ? (unsigned)link.cache_kb : 0u,
		kept ? "and the drive keeps what comes" : "and nothing is kept on the drive");
	if (result != XTREMENET_MOUNTED) {
		give_memory_back();
		return result;
	}
	mounted = true;
	os_log("network: %u entries, %u pieces on the drive, device at %08X", (unsigned)((const XtremenetList *)list)->count, (unsigned)link.kept, address_of(device));
	return XTREMENET_MOUNTED;
}

void plugin_main(HANDLE module)
{
	(void)module;
	event_init(&change);
	for (int i = 0; i < THREADS; i++)
		event_init(&work[i]);
	link.state = 1;
	for (uint32_t times = 0; !link.quit; times++) {
		if (link.asked != link.answered) {
			link.release = 0;
			link.result = mount();
			if (link.result != XTREMENET_MOUNTED)
				os_log("network: not mounted: %u", (unsigned)link.result);
			link.answered = link.asked;
		} else if (link.release && unmount()) {
			link.release = 0;
			link.result = XTREMENET_WAITING;
		}
		if (times % 20 == 0)
			link.beats++;
		os_sleep(50);
	}
	while (!unmount())
		os_sleep(200);
	if (__sync_bool_compare_and_swap(&game_known, true, false))
		ExRegisterTitleTerminateNotification(&game_end, 0);
	leaving = true;
	wake_workers();
	while (workers_running)
		os_sleep(10);
	if (device) {
		IoDeleteDevice(device);
		// Its code has to be here for as long as the kernel has the device.
		while (!device_gone)
			os_sleep(50);
	}
	link.state = 3;
	os_sleep(500); // the launcher still reads this
}
