// SPDX-License-Identifier: GPL-3.0-or-later
// Counts how long the game the launcher started is the one running, in memory and, once a minute, in a small file, so
// that turning the console off in the middle of a game loses a minute at most.
#include "plugin.h"

enum {
	ORDINAL_CURRENT_TITLE = 0x1CF, // XamGetCurrentTitleId
	SETTLED_SECONDS = 3, // how long a title runs before it's taken for the game
	SECONDS_BETWEEN_SAVES = 60,
};

static uint32_t text_length(const char *text)
{
	uint32_t length = 0;
	while (length < XTREMEPAD_PATH_BYTES - 1 && text[length])
		length++;
	return length;
}

// The seconds, a line break and the game's path, which is what src/core/playtime.h reads.
static void save(void)
{
	char text[XTREMEPAD_PATH_BYTES + 16];
	uint32_t length = 0;
	char digits[10];
	int count = 0;
	uint32_t seconds = xtremepad_link.play_seconds;
	do
		digits[count++] = (char)('0' + seconds % 10);
	while ((seconds /= 10) != 0);
	while (count)
		text[length++] = digits[--count];
	text[length++] = '\n';
	for (uint32_t i = 0, end = text_length(xtremepad_link.game); i < end; i++)
		text[length++] = xtremepad_link.game[i];
	text[length++] = '\n';

	const uint16_t name_bytes = (uint16_t)text_length(xtremepad_link.play_file);
	const ANSI_STRING name = { .length = name_bytes, .maximum_length = (uint16_t)(name_bytes + 1), .pointer = xtremepad_link.play_file };
	const OBJECT_ATTRIBUTES attributes = { .name = &name };
	IO_STATUS_BLOCK io_status;
	HANDLE file;
	if (!name_bytes || !NT_SUCCESS(NtCreateFile(&file, GENERIC_WRITE | SYNCHRONIZE, &attributes, &io_status, NULL, FILE_ATTRIBUTE_NORMAL,
						   FILE_SHARE_READ, FILE_OVERWRITE_IF, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE)))
		return;
	const uint64_t start = 0;
	(void)NtWriteFile(file, 0, NULL, NULL, &io_status, text, length, &start);
	(void)NtClose(file);
}

void playtime_tick(void)
{
	static uint32_t (*current_title)(void);
	static uint32_t game_title, settled;
	if (!current_title && !(current_title = (uint32_t(*)(void))find_export("xam.xex", ORDINAL_CURRENT_TITLE)))
		return;
	const uint32_t title = current_title();
	switch (xtremepad_link.play_state) {
	case XTREMEPAD_ARMED:
		if (title == XTREMEPAD_LAUNCHER_TITLE || (settled && title != game_title)) {
			settled = 0;
		} else {
			game_title = title;
			if (++settled == SETTLED_SECONDS) {
				settled = 0;
				xtremepad_link.play_seconds = SETTLED_SECONDS;
				xtremepad_link.play_state = XTREMEPAD_PLAYING;
			}
		}
		break;
	case XTREMEPAD_PLAYING:
		if (title == game_title) {
			if (++xtremepad_link.play_seconds % SECONDS_BETWEEN_SAVES == 0)
				save();
		} else {
			xtremepad_link.play_state = XTREMEPAD_PLAYED;
			// The launcher takes it from memory.
			if (title != XTREMEPAD_LAUNCHER_TITLE)
				save();
		}
		break;
	default: settled = 0; break;
	}
}
