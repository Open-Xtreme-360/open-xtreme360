// SPDX-License-Identifier: GPL-3.0-or-later
#include "xsdk/kernel.h"

uint32_t xtreme360_avatar_signin_info(uint32_t user_index, uint32_t flags, void *info);

// Both structures are the same 40 bytes.
uint32_t xtreme360_avatar_signin_info(uint32_t user_index, uint32_t flags, void *info)
{
	return XamUserGetSigninInfo(user_index, flags, info);
}
