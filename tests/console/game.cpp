// SPDX-License-Identifier: GPL-3.0-or-later
// A game to test with: packed as Games on Demand by tools/make_god.py, it shows that the package mounted and started,
// and whether the plugin still runs beside it. B, or 75 seconds, goes back to whoever launched it.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "imgui.h"
#include "imgui_impl_xsdk.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/xam.h"

namespace {

constexpr uint32_t CONTROLLERS = 4;
constexpr uint32_t BEGIN_TIMEOUT_MS = 1000;
constexpr uint32_t CLEAR_ARGB = 0xFF123A2B;
constexpr uint32_t LOG_FRAMES = 60;
constexpr uint32_t LAST_FRAME = 75 * 60; // ends by itself, so play time can be tried with no one at the console
// Its own .xex is on a read-only package, so its log goes to the HD's root, as the plugin's does.
constexpr char LOG_PATH[] = "hdd:/xtreme360-game.log";
constexpr char PLUGIN_LOG_PATH[] = "hdd:/xtremepad.log";

std::string last_line(const char *path)
{
	FILE *const file = fopen(path, "rb");
	if (!file)
		return {};
	char buffer[128];
	(void)fseek(file, 0, SEEK_END);
	const long size = ftell(file);
	(void)fseek(file, std::max(0L, size - static_cast<long>(sizeof buffer)), SEEK_SET);
	std::string text(buffer, fread(buffer, 1, sizeof buffer, file));
	fclose(file);
	while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
		text.pop_back();
	const size_t start = text.rfind('\n');
	return start == std::string::npos ? text : text.substr(start + 1);
}

void log_line(const char *mode, const std::string &text)
{
	if (FILE *const file = fopen(LOG_PATH, mode)) {
		fprintf(file, "%s\n", text.c_str());
		fclose(file);
	}
}

uint16_t buttons()
{
	uint16_t held = 0;
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		INPUT_STATE input = {};
		if (XamInputGetState(i, 0, &input) == ERROR_SUCCESS)
			held |= input.gamepad.buttons;
	}
	return held;
}

} // namespace

int main()
{
	const std::string image = ExLoadedImageName ? ExLoadedImageName : "?";
	log_line("w", "game: started from " + image);
	char back[XSDK_LAUNCH_DATA_MAX_BYTES] = {};
	(void)xsdk_launch_data(back, sizeof back - 1);

	uint32_t width = 0;
	uint32_t height = 0;
	NTSTATUS status = xsdk_gpu_open();
	if (NT_SUCCESS(status))
		status = xsdk_present_open(XSDK_DISPLAY_720P, 2, 1, &width, &height);
	if (!NT_SUCCESS(status)) {
		log_line("a", "game: the display didn't open");
		return 1;
	}
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	if (!ImGui_ImplXsdk_Init()) {
		log_line("a", "game: ImGui_ImplXsdk_Init failed");
		return 1;
	}

	const std::string plugin_before = last_line(PLUGIN_LOG_PATH);
	std::string plugin = plugin_before;
	bool plugin_alive = false;
	// B held as the game starts isn't B pressed.
	uint16_t held = 0xFFFF;
	for (uint32_t frame = 0;; frame++) {
		const uint16_t now = buttons();
		if (now & ~held & INPUT_GAMEPAD_B || frame == LAST_FRAME)
			break;
		held = now;
		if (frame % LOG_FRAMES == LOG_FRAMES - 1) {
			const std::string line = last_line(PLUGIN_LOG_PATH);
			if (!line.empty() && line != plugin) {
				plugin = line;
				plugin_alive = true;
				log_line("a", "game: the plugin wrote \"" + line + "\"");
			}
		}

		const float x = static_cast<float>(width) / 1280.0f;
		const float y = static_cast<float>(height) / 720.0f;
		ImGui_ImplXsdk_NewFrame(width, height);
		ImGui::NewFrame();
		ImGui::GetStyle().FontSizeBase = 30.0f * std::min(x, y);
		ImGui::SetNextWindowPos(ImVec2(96 * x, 120 * y));
		ImGui::SetNextWindowSize(ImVec2(1088 * x, 520 * y));
		ImGui::Begin("game", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
		ImGui::Text("O jogo de teste abriu!");
		ImGui::Dummy(ImVec2(0, 20 * y));
		ImGui::TextWrapped("Aberto de: %s", image.c_str());
		ImGui::Dummy(ImVec2(0, 20 * y));
		if (plugin_alive)
			ImGui::TextColored(ImVec4(0.5f, 1.0f, 0.6f, 1.0f), "Plugin vivo: %s", plugin.c_str());
		else
			ImGui::TextUnformatted("Plugin: esperando sinal (até 10 segundos)...");
		ImGui::Dummy(ImVec2(0, 20 * y));
		ImGui::Text("Segundos: %u", static_cast<unsigned>(frame / 60));
		ImGui::Text("B volta");
		ImGui::End();
		ImGui::Render();
		uint32_t address = 0;
		if (!NT_SUCCESS(xsdk_present_begin(&address, BEGIN_TIMEOUT_MS))) {
			log_line("a", "game: xsdk_present_begin failed");
			break;
		}
		xsdk_gpu_set_target(width, height);
		ImGui_ImplXsdk_RenderDrawData(ImGui::GetDrawData());
		xsdk_gpu_resolve(address, width, height, CLEAR_ARGB);
		xsdk_present_end();
	}
	log_line("a", std::string("game: ending, back to ") + (back[0] ? back : "the console"));
	ImGui_ImplXsdk_Shutdown();
	ImGui::DestroyContext();
	if (back[0]) {
		(void)xsdk_launch(back, nullptr, 0);
		log_line("a", "game: going back failed");
	}
	return 0;
}
