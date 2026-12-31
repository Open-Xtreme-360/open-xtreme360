// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

#include "pad/link.h"

// The resident plugin (plugin/), which the launcher carries inside, keeps beside itself and loads: it goes on after this
// title ends. Takes up to some seconds, so not on the thread that draws. Null if it couldn't be loaded, which is logged.
XtremepadLink *load_resident();

// Before another title starts or this one ends: waits for what the plugin is doing with the USB ports.
void hold_resident(XtremepadLink *link);
