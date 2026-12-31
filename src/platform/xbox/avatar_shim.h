// SPDX-License-Identifier: GPL-3.0-or-later
// Included ahead of the avatar library's sources, to change two of its calls (avatar_shim.c).
#pragma once
#include <stdbool.h>

#include "xsdk/gpu.h"
#include "xsdk/kernel.h"

#ifdef __cplusplus
extern "C" {
#endif
void xtreme360_avatar_invalidate(uint32_t address, uint32_t bytes);
// Loading writes memory, which any thread may do, but then tells the GPU, which only the one that draws may. Between
// the two calls, both by the one that draws, what the GPU has to be told waits; the second tells it.
void xtreme360_avatar_load_begin(void);
void xtreme360_avatar_load_end(void);
#ifdef __cplusplus
}
#endif

#ifdef XTREME360_AVATAR_LIBRARY
// xsdk has declared it since the version the library was written for, with a structure of its own.
#define XamUserGetSigninInfo xtreme360_avatar_signin_info
#define xsdk_gpu_invalidate xtreme360_avatar_invalidate
#endif
