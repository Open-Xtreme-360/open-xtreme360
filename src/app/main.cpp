// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdlib>
#include <malloc.h>

#include "app/launcher.h"
#include "imgui.h"
#include "imgui_impl_xsdk.h"
#include "ui/canvas.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"

#ifdef XTREME360_DEV
#include "platform/xbox/memory_map.h"
#define MEMORY(stage) xsdk_log_write("memory: " stage ": %s", describe_memory().c_str())
#else
#define MEMORY(stage)
#endif

// An error no one caught. The library's own brings 90 KB along to name it.
namespace __gnu_cxx {
void __verbose_terminate_handler()
{
	xsdk_log_write("ended by an error no one caught");
	x360::events().add("The launcher ended by an error no one caught");
	abort();
}
} // namespace __gnu_cxx

int main()
{
	const x360::Clock::time_point opened = x360::Clock::now();
	// What's larger than this goes back to the console when it's freed, rather than leave a hole in the heap.
	constexpr int APART = 16 * 1024;
	(void)mallopt(M_MMAP_THRESHOLD, APART);
#ifdef XTREME360_DEV
	watch_stack();
	time_heap_waits();
#endif
	MEMORY("at the start");
	if (!NT_SUCCESS(xsdk_gpu_open())) {
		xsdk_log_write("start: opening the GPU failed");
		return 1;
	}
	MEMORY("video open");
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	xsdk_gpu_set_depth_clear(1.0f, 0);
	if (!ImGui_ImplXsdk_Init())
		return 1;
	x360::Canvas::load_fonts();
	MEMORY("letters loaded");
	x360::set_folder_lister(list_hard_drive);
	x360::Launcher launcher;
	MEMORY("launcher made");
	xsdk_log_write("start: time zone %s", getenv("TZ") ? getenv("TZ") : "not set");
	xsdk_log_write("start: ready to draw after %.0f ms", static_cast<double>(x360::milliseconds_since(opened)));
	return launcher.run() ? 0 : 1;
}
