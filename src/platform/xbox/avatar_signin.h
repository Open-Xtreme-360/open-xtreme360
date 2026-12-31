// SPDX-License-Identifier: GPL-3.0-or-later
// Included ahead of the avatar library's sources. xsdk has declared XamUserGetSigninInfo since the version the library
// was written for, with a structure of its own, so the library's declaration takes another name (avatar_signin.c).
#pragma once
#include "xsdk/kernel.h"

#define XamUserGetSigninInfo xtreme360_avatar_signin_info
