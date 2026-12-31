// SPDX-License-Identifier: GPL-3.0-or-later
// The resident plugin that will drive controllers while games run. For now it only proves that it stays alive when
// titles change: it writes a line every few seconds, then unloads itself. It patches nothing.

#include <stdint.h>

#include "xsdk/kernel.h"
#include "xsdk/plugin.h"

enum {
	KERNEL_BUILD = 17559,
	SECONDS_BETWEEN_LINES = 5,
	LINES = 120, // ten minutes
};

// A log here works wherever the plugin was loaded from; the drive's root always exists.
static const char LOG_PATH[] = "\\Device\\Harddisk0\\Partition1\\xtremepad.log";

static void sleep_seconds(int32_t seconds)
{
	int64_t interval = -(int64_t)seconds * 10000000;
	KeDelayExecutionThread(0, 0, &interval);
}

void plugin_main(HANDLE module)
{
	(void)module;
	xsdk_plugin_log_open(LOG_PATH);
	xsdk_plugin_log("xtremepad: loaded, kernel %u", (unsigned)XboxKrnlVersion->build);
	if (XboxKrnlVersion->build != KERNEL_BUILD) {
		xsdk_plugin_log("xtremepad: only kernel %u is supported, unloading", (unsigned)KERNEL_BUILD);
		return;
	}
	for (int32_t line = 1; line <= LINES; line++) {
		sleep_seconds(SECONDS_BETWEEN_LINES);
		xsdk_plugin_log("xtremepad: alive for %d s", (int)(line * SECONDS_BETWEEN_LINES));
	}
	xsdk_plugin_log("xtremepad: done, unloading");
}
