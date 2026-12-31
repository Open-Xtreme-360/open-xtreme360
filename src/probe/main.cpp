// SPDX-License-Identifier: GPL-3.0-or-later
// Checks on the console what the launcher depends on, before the launcher itself is built: drawing, controllers,
// temperatures, finding games, starting a .xex, mounting and starting a package, and a plugin that outlives the title.

#include <algorithm>
#include <string>
#include <vector>

#include "core/library.h"
#include "imgui.h"
#include "imgui_impl_xsdk.h"
#include "probe/console.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/present.h"

namespace {

constexpr uint32_t BEGIN_TIMEOUT_MS = 5000;
constexpr uint32_t CLEAR_ARGB = 0xFF151918;
constexpr uint32_t CONTROLLERS = 4;
constexpr uint32_t TEMPERATURE_FRAMES = 120;
constexpr size_t ROWS = 9;
constexpr char PLUGIN_FILE[] = "xtremepad.xex";

const ImVec4 GREEN(0.30f, 0.80f, 0.42f, 1.0f);
const ImVec4 RED(1.0f, 0.55f, 0.48f, 1.0f);

struct State {
	std::vector<x360::Game> games;
	size_t selected = 0;
	std::optional<Temperatures> temperatures;
	std::vector<Storage> storage;
	std::string message;
	bool message_good = true;
	uint16_t held = 0;
	uint16_t connected[CONTROLLERS] = {};
	bool present[CONTROLLERS] = {};
	const x360::Game *start = nullptr;
};

const char *kind_name(x360::GameKind kind)
{
	switch (kind) {
	case x360::GameKind::Folder: return "Pasta";
	case x360::GameKind::GameOnDemand: return "GOD";
	case x360::GameKind::Arcade: return "XBLA";
	}
	return "";
}

// Returns false to leave.
bool read_input(State &state)
{
	uint16_t buttons = 0;
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		INPUT_STATE input = {};
		state.present[i] = XamInputGetState(i, 0, &input) == ERROR_SUCCESS;
		state.connected[i] = state.present[i] ? input.gamepad.buttons : 0;
		buttons |= state.connected[i];
	}
	const uint16_t pressed = buttons & static_cast<uint16_t>(~state.held);
	state.held = buttons;
	if (pressed & INPUT_GAMEPAD_BACK)
		return false;
	if (pressed & INPUT_GAMEPAD_DPAD_DOWN && state.selected + 1 < state.games.size())
		state.selected++;
	if (pressed & INPUT_GAMEPAD_DPAD_UP && state.selected > 0)
		state.selected--;
	if (pressed & INPUT_GAMEPAD_X) {
		const std::string error = load_plugin(PLUGIN_FILE, (own_folder() + "\\" + PLUGIN_FILE).c_str());
		state.message_good = error.empty();
		state.message = error.empty() ? "Plugin carregado. Abra um jogo e volte." : "Plugin: " + error;
	}
	if (pressed & INPUT_GAMEPAD_A && !state.games.empty())
		state.start = &state.games[state.selected];
	return true;
}

void draw(const State &state, uint32_t width, uint32_t height)
{
	ImGui::SetNextWindowPos(ImVec2(64, 36));
	ImGui::SetNextWindowSize(ImVec2(static_cast<float>(width) - 128, static_cast<float>(height) - 72));
	ImGui::Begin("probe", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
	ImGui::Text("Xtreme360: teste no console, kernel %u", XboxKrnlVersion->build);
	if (state.temperatures)
		ImGui::Text("Temperaturas: CPU %.0f, GPU %.0f, memoria %.0f, placa %.0f", state.temperatures->cpu,
			state.temperatures->gpu, state.temperatures->memory, state.temperatures->board);
	else
		ImGui::TextColored(RED, "Temperaturas: sem leitura valida");
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		if (i > 0)
			ImGui::SameLine(0, 28);
		ImGui::TextColored(state.present[i] ? GREEN : ImVec4(0.55f, 0.6f, 0.58f, 1), "Controle %u: %04X",
			static_cast<unsigned>(i + 1), state.connected[i]);
	}
	for (const Storage &storage : state.storage)
		ImGui::Text("%s: %.1f GB livres de %.1f GB", storage.name, static_cast<double>(storage.free_bytes) / 1e9,
			static_cast<double>(storage.total_bytes) / 1e9);
	ImGui::Dummy(ImVec2(0, 14));
	ImGui::Text("%u jogos e apps encontrados", static_cast<unsigned>(state.games.size()));
	const size_t first = state.selected < ROWS ? 0 : state.selected - ROWS + 1;
	for (size_t i = first; i < std::min(state.games.size(), first + ROWS); i++) {
		const x360::Game &game = state.games[i];
		ImGui::TextColored(i == state.selected ? GREEN : ImVec4(0.95f, 0.96f, 0.96f, 1), "%s %s  (%s, %08X)",
			i == state.selected ? ">" : "  ", game.name.c_str(), kind_name(game.kind), static_cast<unsigned>(game.title_id));
	}
	ImGui::Dummy(ImVec2(0, 14));
	if (!state.message.empty())
		ImGui::TextColored(state.message_good ? GREEN : RED, "%s", state.message.c_str());
	ImGui::Text("A abre   X carrega o plugin   Back sai");
	ImGui::End();
}

// Runs until a game is chosen, which it returns, or null to leave.
const x360::Game *run(State &state, uint32_t width, uint32_t height)
{
	for (uint32_t frame = 0;; frame++) {
		if (!read_input(state))
			return nullptr;
		if (state.start)
			return state.start;
		if (frame % TEMPERATURE_FRAMES == 0)
			state.temperatures = read_temperatures();

		ImGui_ImplXsdk_NewFrame(width, height);
		ImGui::NewFrame();
		draw(state, width, height);
		ImGui::Render();
		uint32_t address = 0;
		const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("probe: xsdk_present_begin failed: 0x%08X", static_cast<unsigned>(status));
			return nullptr;
		}
		xsdk_gpu_set_target(width, height);
		ImGui_ImplXsdk_RenderDrawData(ImGui::GetDrawData());
		xsdk_gpu_resolve(address, width, height, CLEAR_ARGB);
		xsdk_present_end();
	}
}

} // namespace

int main()
{
	State state;
	xsdk_log_write("probe: running from %s", own_folder().c_str());
	state.storage = list_storage();
	state.games = x360::scan_library({
		{ "hdd:/Games", "hdd:/Apps", "hdd:/tools", "usb:/Games", "usb:/Apps" },
		{ "hdd:/Content/0000000000000000" },
	});
	for (const x360::Game &game : state.games)
		xsdk_log_write("probe: found %s, %s, %08X, %s", kind_name(game.kind), game.name.c_str(),
			static_cast<unsigned>(game.title_id), game.path.c_str());

	uint32_t width = 0;
	uint32_t height = 0;
	NTSTATUS status = xsdk_gpu_open();
	if (NT_SUCCESS(status))
		status = xsdk_present_open(XSDK_DISPLAY_720P, 2, 1, &width, &height);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("probe: opening the display failed: 0x%08X", static_cast<unsigned>(status));
		return 1;
	}
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	ImGui::GetStyle().FontSizeBase = 24.0f;
	if (!ImGui_ImplXsdk_Init()) {
		xsdk_log_write("probe: ImGui_ImplXsdk_Init failed");
		return 1;
	}

	// A launch returns only if it failed; then the reason shows and the list goes on.
	while (const x360::Game *const game = run(state, width, height)) {
		state.start = nullptr;
		state.message = game->kind == x360::GameKind::Folder ? launch_xex(game->path) : launch_package(game->path);
		state.message_good = false;
		xsdk_log_write("probe: %s: %s", game->name.c_str(), state.message.c_str());
	}
	ImGui_ImplXsdk_Shutdown();
	ImGui::DestroyContext();
	return 0;
}
