// SPDX-License-Identifier: GPL-3.0-or-later
// The resident plugin: it stays loaded while games run, counts play time and lets other controllers work. The launcher
// loads it and tells it what to do through xtremepad_link; it's never in DashLaunch's list.
#include "plugin.h"

enum { KERNEL_BUILD = 17559 };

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

void write_code(uint32_t *at, uint32_t instruction)
{
	*(volatile uint32_t *)at = instruction;
	__asm__ volatile("dcbst 0, %0; sync; icbi 0, %0; sync; isync" : : "r"(at) : "memory");
}

// Turns on or off what changed in what the launcher wants.
static void follow_wanted(void)
{
	const uint32_t wanted = xtremepad_link.quit ? 0 : xtremepad_link.wanted;
	const uint32_t active = xtremepad_link.active;
	if ((wanted & XTREMEPAD_UNLOCK) && !((active | xtremepad_link.refused) & XTREMEPAD_UNLOCK)) {
		if (unlock_on()) {
			xtremepad_link.active |= XTREMEPAD_UNLOCK;
			usb_offer_again();
		} else
			xtremepad_link.refused |= XTREMEPAD_UNLOCK;
	} else if (!(wanted & XTREMEPAD_UNLOCK) && (active & XTREMEPAD_UNLOCK)) {
		unlock_off();
		xtremepad_link.active &= ~(uint32_t)XTREMEPAD_UNLOCK;
	}
}

void plugin_main(HANDLE module)
{
	(void)module;
	uint32_t offer = 0;
	const bool supported = XboxKrnlVersion->build == KERNEL_BUILD;
	if (supported)
		(void)usb_open();
	xtremepad_link.state = supported ? XTREMEPAD_READY : XTREMEPAD_UNSUPPORTED;
	while (supported && !xtremepad_link.quit) {
		// Ten times a second, so that a change in Settings shows at once.
		for (int i = 0; i < 10 && !xtremepad_link.quit; i++) {
			follow_wanted();
			sleep_ms(100);
		}
		if (offer != xtremepad_link.offer) {
			offer = xtremepad_link.offer;
			usb_offer_again();
		}
		playtime_tick();
		usb_tick();
		xtremepad_link.beats++;
	}
	follow_wanted();
	while (supported && !usb_close())
		sleep_ms(1000);
	xtremepad_link.state = supported ? XTREMEPAD_GONE : XTREMEPAD_UNSUPPORTED;
	// The launcher still reads this, and any call into the code that was changed has long returned.
	while (!supported && !xtremepad_link.quit)
		sleep_ms(200);
	sleep_ms(500);
}
