// SPDX-License-Identifier: GPL-3.0-or-later
// Where the memory goes, for test builds only.
#pragma once
#include <cstdint>
#include <string>

// What the kernel counts by kind, and the heap, in KB. Short enough for a line of the log.
std::string describe_memory();
// Every block the GPU reads, with who asked for it, and how deep each thread's stack has gone.
std::string list_memory();
// Counts the stack of the thread that calls it; those started later count themselves.
void watch_stack();
// Times how long the thread that calls it waits for the others to leave the heap.
void time_heap_waits();
// That wait since last asked, in microseconds.
uint32_t take_heap_wait();
