// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/xbox/avatar_shim.h"

enum { RANGES_MAX = 512 };

static struct {
	uint32_t first, end;
} ranges[RANGES_MAX];
static uint32_t range_count;
static bool loading;

uint32_t xtreme360_avatar_signin_info(uint32_t user_index, uint32_t flags, void *info);

// Both structures are the same 40 bytes.
uint32_t xtreme360_avatar_signin_info(uint32_t user_index, uint32_t flags, void *info)
{
	return XamUserGetSigninInfo(user_index, flags, info);
}

void xtreme360_avatar_invalidate(uint32_t address, uint32_t bytes)
{
	if (!loading) {
		xsdk_gpu_invalidate(address, bytes);
		return;
	}
	const uint32_t end = address + bytes;
	if (range_count < RANGES_MAX) {
		ranges[range_count].first = address;
		ranges[range_count++].end = end;
		return;
	}
	// More than expected: the last one grows to cover it too.
	if (address < ranges[RANGES_MAX - 1].first)
		ranges[RANGES_MAX - 1].first = address;
	if (end > ranges[RANGES_MAX - 1].end)
		ranges[RANGES_MAX - 1].end = end;
}

void xtreme360_avatar_load_begin(void) { loading = true; }

void xtreme360_avatar_load_end(void)
{
	loading = false;
	for (uint32_t i = 0; i < range_count; i++)
		xsdk_gpu_invalidate(ranges[i].first, ranges[i].end - ranges[i].first);
	range_count = 0;
}
