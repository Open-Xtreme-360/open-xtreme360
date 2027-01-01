// SPDX-License-Identifier: GPL-3.0-or-later
// The resident plugin: it stays loaded while games run and counts play time. The launcher loads it and talks to it
// through xtremepad_link; it's never in DashLaunch's list.
#include "plugin.h"

XtremepadLink xtremepad_link __attribute__((aligned(16), section(".data"))) = {
	.magic = { 'x', 't', 'r', 'e', 'm', 'e', 'p', 'a', 'd', ' ', 'l', 'i', 'n', 'k', ' ', '1' },
	.version = XTREMEPAD_VERSION,
	.state = XTREMEPAD_STARTING,
};

void *find_export(const char *module, uint32_t ordinal)
{
	HANDLE handle = 0;
	void *address = NULL;
	if (XexGetModuleHandle(module, &handle) != 0 || !NT_SUCCESS(XexGetProcedureAddress(handle, ordinal, &address)))
		return NULL;
	return address;
}

void sleep_ms(uint32_t milliseconds)
{
	const int64_t interval = -(int64_t)milliseconds * 10000;
	KeDelayExecutionThread(0, 0, &interval);
}

void plugin_main(HANDLE module)
{
	(void)module;
	xtremepad_link.state = XTREMEPAD_READY;
	while (!xtremepad_link.quit) {
		for (int i = 0; i < 10 && !xtremepad_link.quit; i++)
			sleep_ms(100);
		playtime_tick();
		xtremepad_link.beats++;
	}
	xtremepad_link.state = XTREMEPAD_GONE;
	sleep_ms(500); // the launcher still reads this
}
