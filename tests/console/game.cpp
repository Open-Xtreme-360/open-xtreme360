// SPDX-License-Identifier: GPL-3.0-or-later
// A game to test with: packed as Games on Demand by tools/make_god.py, it shows that the package mounted and started,
// and whether the plugin still runs beside it. B, or 75 seconds, goes back to whoever launched it.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_impl_xsdk.h"
#include "ui/assets.h"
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

float milliseconds()
{
	return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// How the drive it was started from reads, if there's a speed.bin beside it, of 64 MB or more: each 64-bit number in it is
// its own place. What a game does: a long read, then small ones here and there.
bool measure_reads()
{
	FILE *const file = fopen("game:/speed.bin", "rb");
	if (!file)
		return false;
	setvbuf(file, nullptr, _IONBF, 0);
	constexpr size_t LONG = 256 * 1024, SHORT = 32 * 1024, LONG_TOTAL = 32 * 1024 * 1024;
	std::vector<uint64_t> buffer(LONG / sizeof(uint64_t));
	size_t wrong = 0;
	const auto read = [&](size_t at, size_t bytes) {
		const float start = milliseconds();
		const bool good = fseek(file, static_cast<long>(at), SEEK_SET) == 0 && fread(buffer.data(), 1, bytes, file) == bytes;
		const float took = milliseconds() - start;
		for (size_t i = 0; i < bytes / sizeof(uint64_t); i++)
			wrong += !good || buffer[i] != at + i * sizeof(uint64_t);
		return took;
	};
	std::vector<float> times;
	float total = 0;
	const auto tell = [&](const char *what, size_t bytes) {
		std::sort(times.begin(), times.end());
		char line[200];
		snprintf(line, sizeof line, "game: %s: %.2f MB/s; each read median %.1f ms, 9 in 10 within %.1f, longest %.1f; %zu wrong", what,
			static_cast<float>(bytes) / 1000.0f / total, times[times.size() / 2], times[times.size() * 9 / 10], times.back(), wrong);
		log_line("a", line);
		times.clear();
		total = 0;
	};
	for (size_t at = 0; at < LONG_TOTAL; at += LONG) {
		times.push_back(read(at, LONG));
		total += times.back();
	}
	tell("in a row", LONG_TOTAL);
	constexpr size_t READS = 100;
	uint32_t place = 360;
	for (size_t i = 0; i < READS; i++) {
		place = place * 1664525 + 1013904223;
		times.push_back(read(place % (64 * 1024 * 1024 / SHORT - 1) * SHORT, SHORT));
		total += times.back();
	}
	tell("here and there", READS * SHORT);
	fclose(file);
	std::string names;
	if (DIR *const folder = opendir("game:/")) {
		while (const dirent *const one = readdir(folder))
			names += std::string(" ") + one->d_name;
		closedir(folder);
	}
	FILE *const written = fopen("game:/written.txt", "wb");
	log_line("a", "game: beside it:" + names + "; " + (written ? "it can be written" : "it can't be written"));
	if (written)
		fclose(written);
	return true;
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

	ImFontConfig font;
	font.FontDataOwnedByAtlas = false;
	ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<char *>(x360::assets::text_regular().data()), static_cast<int>(x360::assets::text_regular().size()), 0.0f, &font);
	const uint32_t last_frame = measure_reads() ? 2 * 60 : LAST_FRAME;

	const std::string plugin_before = last_line(PLUGIN_LOG_PATH);
	std::string plugin = plugin_before;
	bool plugin_alive = false;
	// B held as the game starts isn't B pressed.
	uint16_t held = 0xFFFF;
	for (uint32_t frame = 0;; frame++) {
		const uint16_t now = buttons();
		if (now & ~held & INPUT_GAMEPAD_B || frame == last_frame)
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
