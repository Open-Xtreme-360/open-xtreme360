// SPDX-License-Identifier: GPL-3.0-or-later
// The plugin's place among the console's USB drivers. For now it only looks: Usbd, the kernel's USB driver, offers each
// interface of a device to the drivers in its list, and the plugin's entry notes who came and claims none. It also asks
// Usbd to offer again what no driver took, so that a controller needn't be plugged in again after the unlock.
//
// The addresses and rules are for kernel 17559, from Jacckii's Xbox360-Series-Controllers-Native (GPL-3.0). Usbd takes no
// locks: its list and its calls are only touched from a DPC on its own processor.
#include "plugin.h"

enum {
	ORDINAL_INITIALIZE_DPC = 0x6F,
	ORDINAL_INSERT_QUEUE_DPC = 0x7B,
	ORDINAL_EXECUTABLE_MODULE = 403, // a variable
	ORDINAL_RESET_UNRECOGNIZED = 890,
	PARKED_COUNT = 20,
	EVENT_AT = 0x1C, // in the context of the call that offers again
	TITLE_SETTLED_SECONDS = 8,
	RESET_LIMIT_SECONDS = 10,
};

#define DRIVER_LIST ((UsbDriver *)0x801A8048)
#define WIRELESS_DRIVER ((const UsbDriver *)0x80172598)
#define USBD_DPC ((const volatile uint8_t *)0x801721D0)
#define PARKED ((const volatile uint32_t *)0x801A7FA0) // a device and a mask each
#define RESET_UNRECOGNIZED_AT 0x800D9BB8u

typedef struct UsbDriver {
	struct UsbDriver *next, *previous;
	uint32_t flags;
	void (*add_device)(void *node);
	void (*remove_device)(void *node);
	uint32_t (*match)(const uint8_t *interface, const uint8_t *device, struct UsbDriver *self);
	void (*after_add)(void *node, uint32_t one, void *context);
} UsbDriver;

typedef struct Dpc {
	uint16_t type;
	uint8_t inserted;
	uint8_t processor; // plus one
	void *links[2];
	void (*routine)(struct Dpc *dpc, void *context, void *one, void *two);
	void *context, *one, *two;
} Dpc;

static void (*initialize_dpc)(Dpc *dpc, void (*routine)(Dpc *, void *, void *, void *), void *context);
static uint32_t (*insert_dpc)(Dpc *dpc, void *one, void *two);
static void (*reset_unrecognized)(void *context);
static const volatile HANDLE *executable_module;

static UsbDriver driver;
static volatile bool linked;
static Dpc link_dpc, unlink_dpc, reset_dpc;
static uint8_t reset_context[0x1000] __attribute__((aligned(16)));
static bool resetting, reset_wanted;

static uint32_t match(const uint8_t *interface, const uint8_t *device, UsbDriver *self)
{
	(void)self;
	const uint32_t at = xtremepad_link.offered_count;
	XtremepadOffer *const offer = &xtremepad_link.offered[at % XTREMEPAD_OFFERS];
	offer->model = (uint32_t)device[9] << 24 | (uint32_t)device[8] << 16 | (uint32_t)device[11] << 8 | device[10];
	offer->kind = (uint32_t)interface[2] << 24 | (uint32_t)interface[5] << 16 | (uint32_t)interface[6] << 8 | interface[7];
	__asm__ volatile("lwsync" : : : "memory");
	xtremepad_link.offered_count = at + 1;
	return 0;
}

// Never called, as match takes nothing.
static void ignore_device(void *node) { (void)node; }

static void link_driver(Dpc *dpc, void *context, void *one, void *two)
{
	(void)dpc, (void)context, (void)one, (void)two;
	driver.next = DRIVER_LIST->next;
	driver.previous = DRIVER_LIST;
	driver.next->previous = &driver;
	DRIVER_LIST->next = &driver;
	linked = true;
}

static void unlink_driver(Dpc *dpc, void *context, void *one, void *two)
{
	(void)dpc, (void)context, (void)one, (void)two;
	driver.previous->next = driver.next;
	driver.next->previous = driver.previous;
	linked = false;
}

static void offer_again(Dpc *dpc, void *context, void *one, void *two)
{
	(void)dpc, (void)one, (void)two;
	reset_unrecognized(context);
}

static void run_on_usbd(Dpc *dpc, void (*routine)(Dpc *, void *, void *, void *), void *context)
{
	initialize_dpc(dpc, routine, context);
	dpc->processor = USBD_DPC[3];
	insert_dpc(dpc, NULL, NULL);
}

static bool wait_until_linked_is(bool value)
{
	for (int i = 0; i < 100 && linked != value; i++)
		sleep_ms(10);
	return linked == value;
}

bool usb_open(void)
{
	*(void **)&initialize_dpc = find_export("xboxkrnl.exe", ORDINAL_INITIALIZE_DPC);
	*(void **)&insert_dpc = find_export("xboxkrnl.exe", ORDINAL_INSERT_QUEUE_DPC);
	*(void **)&reset_unrecognized = find_export("xboxkrnl.exe", ORDINAL_RESET_UNRECOGNIZED);
	*(void **)&executable_module = find_export("xboxkrnl.exe", ORDINAL_EXECUTABLE_MODULE);
	if (!initialize_dpc || !insert_dpc)
		return false;
	const uint32_t *const reset_code = (const uint32_t *)RESET_UNRECOGNIZED_AT;
	if ((uint32_t)reset_unrecognized != RESET_UNRECOGNIZED_AT || reset_code[0] != 0x7D8802A6 || reset_code[1] != 0x4803300D)
		reset_unrecognized = NULL;
	// The code that walks the list, the wireless receiver's entry in it and Usbd's own DPC.
	if (*(const uint32_t *)0x800D6184 != 0x3D60801B || *(const uint32_t *)0x800D618C != 0x3BCB8048
		|| (uint32_t)WIRELESS_DRIVER->add_device != 0x800F3400 || *(const volatile uint16_t *)USBD_DPC != 0x0013)
		return false;
	driver.flags = WIRELESS_DRIVER->flags;
	driver.add_device = driver.remove_device = ignore_device;
	driver.match = match;
	run_on_usbd(&link_dpc, link_driver, NULL);
	return wait_until_linked_is(true);
}

bool usb_close(void)
{
	// What it's doing needs reset_context.
	for (int i = 0; i < RESET_LIMIT_SECONDS && resetting; i++) {
		sleep_ms(1000);
		usb_tick();
	}
	if (resetting)
		return false;
	if (!linked)
		return true;
	run_on_usbd(&unlink_dpc, unlink_driver, NULL);
	return wait_until_linked_is(false);
}

void usb_offer_again(void) { reset_wanted = true; }

void usb_tick(void)
{
	static HANDLE title;
	static uint32_t settled;
	const volatile int32_t *const done = (const volatile int32_t *)(reset_context + EVENT_AT + 4);
	uint32_t parked = 0;
	for (int i = 0; i < PARKED_COUNT; i++)
		parked += PARKED[i * 2] != 0;
	xtremepad_link.parked = parked;

	if (resetting) {
		if (*done) {
			resetting = false;
			xtremepad_link.busy = 0;
		}
		return;
	}
	// A change of titles resets those ports itself, and both at once can hang the console.
	const HANDLE now = executable_module ? *executable_module : 0;
	settled = now == title ? settled + 1 : 0;
	title = now;
	if (!reset_wanted || !linked || !reset_unrecognized || !executable_module || settled < TITLE_SETTLED_SECONDS)
		return;
	xtremepad_link.busy = 1;
	__asm__ volatile("sync" : : : "memory");
	if (xtremepad_link.hold) {
		xtremepad_link.busy = 0;
		return;
	}
	reset_wanted = false;
	if (!parked) {
		xtremepad_link.busy = 0;
		return;
	}
	for (uint32_t i = 0; i < sizeof reset_context; i++)
		reset_context[i] = 0;
	// An event no one waits on: its list points to itself.
	uint32_t *const event = (uint32_t *)(reset_context + EVENT_AT);
	event[2] = event[3] = (uint32_t)&event[2];
	resetting = true;
	xtremepad_link.resets++;
	run_on_usbd(&reset_dpc, offer_again, reset_context);
}
