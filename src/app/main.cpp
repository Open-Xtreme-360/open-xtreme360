// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdlib>

#include "app/launcher.h"
#include "imgui.h"
#include "imgui_impl_xsdk.h"
#include "ui/canvas.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"

int main()
{
	const x360::Clock::time_point opened = x360::Clock::now();
	if (!NT_SUCCESS(xsdk_gpu_open())) {
		xsdk_log_write("start: opening the GPU failed");
		return 1;
	}
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	xsdk_gpu_set_depth_clear(1.0f, 0);
	if (!ImGui_ImplXsdk_Init())
		return 1;
	x360::Canvas::load_fonts();
	x360::Launcher launcher;
	xsdk_log_write("start: time zone %s", getenv("TZ") ? getenv("TZ") : "not set");
	xsdk_log_write("start: ready to draw after %.0f ms", static_cast<double>(x360::milliseconds_since(opened)));
	return launcher.run() ? 0 : 1;
}
