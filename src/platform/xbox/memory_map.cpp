// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/xbox/memory_map.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <malloc.h>
#include <mutex>
#include <utility>

#include "imgui.h"
#include "imgui_internal.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"

// The linker sends the SDK's calls to these here (CMakeLists.txt), and __real_ ones are its own.
extern "C" {
volatile uint32_t *__real_xsdk_gpu_alloc(uint32_t size_bytes);
void __real_xsdk_gpu_free(volatile uint32_t *memory);
NTSTATUS __real_xsdk_thread_create(HANDLE *thread, uint32_t stack_bytes, XsdkThreadEntry entry, void *context);
volatile uint32_t *__wrap_xsdk_gpu_alloc(uint32_t size_bytes);
void __wrap_xsdk_gpu_free(volatile uint32_t *memory);
NTSTATUS __wrap_xsdk_thread_create(HANDLE *thread, uint32_t stack_bytes, XsdkThreadEntry entry, void *context);
struct __lock;
void __real___retarget_lock_acquire_recursive(struct __lock *lock);
void __wrap___retarget_lock_acquire_recursive(struct __lock *lock);
}

namespace {

struct Block {
	volatile uint32_t *memory;
	uint32_t bytes;
	void *asker;
};
struct Stack {
	const uint32_t *top, *bottom;
	uint32_t deepest; // in KB, kept once its thread ends
	void *entry;
};
struct Start {
	XsdkThreadEntry entry;
	void *context;
};

constexpr uint32_t UNTOUCHED = 0xA5C3A5C3;
std::mutex mutex;
std::array<Block, 256> blocks;
std::array<Stack, 48> stacks;

// The processor control region has the running thread's stack (xsdk's exit.c).
Stack own_stack(void *entry)
{
	uint32_t region;
	__asm__ volatile("mr %0, 13" : "=r"(region));
	const uint32_t *const words = reinterpret_cast<const uint32_t *>(region + 0x70);
	const Stack stack = { reinterpret_cast<const uint32_t *>(words[0]), reinterpret_cast<const uint32_t *>(words[1]), 0, entry };
	// Marks what's far enough below this call to be free.
	constexpr uint32_t MARGIN = 2048;
	volatile uint32_t *at = const_cast<uint32_t *>(stack.bottom);
	const uintptr_t here = reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
	while (reinterpret_cast<uintptr_t>(at) < here - MARGIN)
		*at++ = UNTOUCHED;
	return stack;
}

// The first word of the stack that changed is as deep as it went.
uint32_t depth_kb(const Stack &stack)
{
	const uint32_t *at = stack.bottom;
	while (at < stack.top && *at == UNTOUCHED)
		at++;
	return static_cast<uint32_t>(stack.top - at) / 256;
}

Stack *take_stack(const Stack &stack)
{
	const std::lock_guard lock(mutex);
	for (Stack &one : stacks) {
		if (!one.entry) {
			one = stack;
			return &one;
		}
	}
	return nullptr;
}

uint32_t run_watched(void *context)
{
	const Start start = *static_cast<Start *>(context);
	delete static_cast<Start *>(context);
	Stack *const stack = take_stack(own_stack(reinterpret_cast<void *>(start.entry)));
	const uint32_t code = start.entry(start.context);
	if (stack) {
		const std::lock_guard lock(mutex);
		stack->deepest = depth_kb(*stack);
		stack->top = nullptr;
	}
	return code;
}

uint32_t drawing_thread, heap_wait_us;

uint32_t this_thread()
{
	constexpr uint32_t CURRENT_THREAD = 0x100; // in the processor's region, which r13 points at
	uint32_t region;
	__asm__ volatile("mr %0, 13" : "=r"(region));
	return *reinterpret_cast<volatile uint32_t *>(region + CURRENT_THREAD);
}

} // namespace

volatile uint32_t *__wrap_xsdk_gpu_alloc(uint32_t size_bytes)
{
	volatile uint32_t *const memory = __real_xsdk_gpu_alloc(size_bytes);
	const std::lock_guard lock(mutex);
	for (Block &block : blocks) {
		if (memory && !block.memory) {
			block = { memory, size_bytes, __builtin_return_address(0) };
			break;
		}
	}
	return memory;
}

void __wrap_xsdk_gpu_free(volatile uint32_t *memory)
{
	{
		const std::lock_guard lock(mutex);
		for (Block &block : blocks) {
			if (block.memory == memory)
				block = {};
		}
	}
	__real_xsdk_gpu_free(memory);
}

NTSTATUS __wrap_xsdk_thread_create(HANDLE *thread, uint32_t stack_bytes, XsdkThreadEntry entry, void *context)
{
	Start *const start = new Start{ entry, context };
	const NTSTATUS status = __real_xsdk_thread_create(thread, stack_bytes, run_watched, start);
	if (!NT_SUCCESS(status))
		delete start;
	return status;
}

void watch_stack() { (void)take_stack(own_stack(__builtin_return_address(0))); }

std::string describe_memory()
{
	MM_QUERY_STATISTICS_RESULT s = {};
	s.size = sizeof s;
	if (!NT_SUCCESS(MmQueryStatistics(&s)))
		return "unknown";
	const auto kb = [](uint32_t pages) { return static_cast<unsigned>(pages * 4); };
	const struct mallinfo heap = mallinfo();
	const MM_QUERY_STATISTICS_SECTION &t = s.title;
	// The kernel keeps 32 MB of the whole for itself and the Xbox menu.
	constexpr unsigned SYSTEM_KB = 32 * 1024;
	char line[400];
	snprintf(line, sizeof line,
		"system %u KB free | own %u KB: video %u, program %u, stacks %u, data %u, pool %u, kernel's heap %u, tables and cache %u | malloc: arena %u, taken %u, mapped %u",
		kb(s.system.available_pages), kb(s.total_physical_pages) - SYSTEM_KB - kb(t.available_pages), kb(t.physical_pages), kb(t.image_pages), kb(t.stack_pages),
		kb(t.virtual_pages), kb(t.pool_pages), kb(t.heap_pages), kb(t.page_table_pages + t.cache_pages), static_cast<unsigned>(heap.arena) >> 10,
		static_cast<unsigned>(heap.uordblks) >> 10, static_cast<unsigned>(heap.hblkhd) >> 10);
	return line;
}

std::string list_memory()
{
	std::string list = describe_memory();
	char line[160];
	XsdkGpuStats gpu;
	xsdk_gpu_stats(&gpu);
	snprintf(line, sizeof line, "; commands: %llu KB in %u frames, %u waits, %llu us", static_cast<unsigned long long>(gpu.dwords / 256),
		static_cast<unsigned>(gpu.swaps), static_cast<unsigned>(gpu.waits), static_cast<unsigned long long>(gpu.waited_us));
	list += line;
	const ImFontAtlas &letters = *ImGui::GetIO().Fonts;
	if (letters.TexData && letters.Builder) {
		snprintf(line, sizeof line, "; letters: %dx%d, %d bytes a dot, %d KB of dots used, down to line %d", letters.TexData->Width,
			letters.TexData->Height, letters.TexData->BytesPerPixel, letters.Builder->RectsPackedSurface >> 10, letters.TexData->UsedRect.h);
		list += line;
	}
	const std::lock_guard lock(mutex);
	for (const Block &block : blocks) {
		if (block.memory) {
			snprintf(line, sizeof line, "; video %u KB %p", static_cast<unsigned>(block.bytes >> 10), block.asker);
			list += line;
		}
	}
	for (const Stack &stack : stacks) {
		if (stack.entry) {
			snprintf(line, sizeof line, "; stack %u of %u KB %p%s", static_cast<unsigned>(stack.top ? depth_kb(stack) : stack.deepest),
				static_cast<unsigned>(stack.top ? static_cast<uint32_t>(stack.top - stack.bottom) / 256 : 0), stack.entry, stack.top ? "" : " ended");
			list += line;
		}
	}
	return list;
}

void __wrap___retarget_lock_acquire_recursive(struct __lock *lock)
{
	if (this_thread() != drawing_thread) {
		__real___retarget_lock_acquire_recursive(lock);
		return;
	}
	const auto began = std::chrono::steady_clock::now();
	__real___retarget_lock_acquire_recursive(lock);
	heap_wait_us += static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count());
}

void time_heap_waits() { drawing_thread = this_thread(); }

uint32_t take_heap_wait() { return std::exchange(heap_wait_us, 0); }
