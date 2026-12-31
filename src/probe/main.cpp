// SPDX-License-Identifier: GPL-3.0-or-later
// Checks on the console what the launcher depends on, before the launcher itself is built: drawing, controllers,
// temperatures, finding games, starting a .xex, mounting and starting a package, and a plugin that outlives the title.

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "core/library.h"
#include "core/library_worker.h"
#include "imgui.h"
#include "imgui_impl_xsdk.h"
#include "probe/console.h"
#include "xsdk/avatar.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/thread.h"

namespace {

// tools/make_god.py's package of src/probe/game.cpp.
constexpr uint32_t TEST_GAME = 0x58334754;
constexpr uint32_t BEGIN_TIMEOUT_MS = 5000;
constexpr uint32_t CLEAR_ARGB = 0xFF151918;
constexpr uint32_t CONTROLLERS = 4;
constexpr uint32_t TEMPERATURE_FRAMES = 120;
constexpr size_t ROWS = 8;
constexpr uint32_t REPORT_FRAMES = 600;
// The screen's thread starts on hardware thread 0. The library's gets the third core, which nothing else uses.
constexpr uint32_t LIBRARY_THREAD = 4;
constexpr char LIBRARY_FILE[] = "game:/library.json";
constexpr char PLUGIN_FILE[] = "xtremepad.xex";

const ImVec4 GREEN(0.30f, 0.80f, 0.42f, 1.0f);
const ImVec4 RED(1.0f, 0.55f, 0.48f, 1.0f);

using Clock = std::chrono::steady_clock;

float milliseconds_since(Clock::time_point start)
{
	return std::chrono::duration<float, std::milli>(Clock::now() - start).count();
}

// What the CPU and the GPU spent on each frame since the last report, without the waits between frames.
struct FrameTimes {
	float cpu_total = 0, cpu_worst = 0;
	float gpu_total = 0, gpu_worst = 0;
	uint32_t frames = 0, gpu_frames = 0;
	uint32_t missed = 0; // the display's own count when this report began
};

struct State {
	x360::SavedLibrary library;
	std::optional<x360::LibraryWorker> worker;
	Clock::time_point scan_started;
	FrameTimes times;
	std::string times_text;
	size_t selected = 0;
	std::optional<Temperatures> temperatures;
	std::vector<Storage> storage;
	std::string message;
	bool message_good = true;
	uint16_t held = 0;
	uint16_t connected[CONTROLLERS] = {};
	bool present[CONTROLLERS] = {};
	const x360::Game *start = nullptr;
	XsdkAvatar *avatar = nullptr;
	bool load_avatar = false;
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

std::string load_pad_plugin()
{
	return load_plugin(PLUGIN_FILE, (own_folder() + "\\" + PLUGIN_FILE).c_str());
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
	if (pressed & INPUT_GAMEPAD_DPAD_DOWN && state.selected + 1 < state.library.games.size())
		state.selected++;
	if (pressed & INPUT_GAMEPAD_DPAD_UP && state.selected > 0)
		state.selected--;
	if (pressed & INPUT_GAMEPAD_X) {
		const std::string error = load_pad_plugin();
		state.message_good = error.empty();
		state.message = error.empty() ? "Plugin carregado. Abra um jogo e volte." : "Plugin: " + error;
	}
	if (pressed & INPUT_GAMEPAD_Y && !state.avatar)
		state.load_avatar = true;
	if (pressed & INPUT_GAMEPAD_A && !state.library.games.empty())
		state.start = &state.library.games[state.selected];
	return true;
}

// The avatar of the first profile signed in. Its log lines show how far it got if the console stops here.
void load_avatar(State &state)
{
	int result = XSDK_AVATAR_ERROR_NOT_FOUND;
	for (uint32_t user = 0; user < CONTROLLERS && result != XSDK_AVATAR_OK; user++) {
		xsdk_log_write("probe: loading the avatar of user %u", static_cast<unsigned>(user));
		result = xsdk_avatar_load_profile(&state.avatar, user);
		xsdk_log_write("probe: avatar result %d", result);
	}
	state.message_good = result == XSDK_AVATAR_OK;
	if (result != XSDK_AVATAR_OK) {
		state.avatar = nullptr;
		state.message = "Avatar: erro " + std::to_string(result) + ". Entre com um perfil que tenha avatar.";
		return;
	}
	state.message = "Avatar carregado do seu perfil.";
	(void)xsdk_avatar_play(state.avatar, XSDK_AVATAR_ANIMATION_WAVE, XSDK_AVATAR_ONCE);
	(void)xsdk_avatar_queue(state.avatar, XSDK_AVATAR_ANIMATION_STAND, XSDK_AVATAR_LOOP);
}

// On the right of the screen, which is 16:9 whatever size the picture is drawn at.
void draw_avatar(const State &state)
{
	const float eye[3] = { -1.1f, 1.2f, 4.6f };
	const float target[3] = { -1.1f, 0.85f, 0.0f };
	float view_projection[16];
	xsdk_avatar_camera(view_projection, eye, target, 0.5f, 16.0f / 9.0f, 0.1f, 30.0f);
	XsdkDepthStencil setting = {};
	setting.depth_test = true;
	setting.depth_write = true;
	setting.depth_compare = XSDK_COMPARE_LESS_EQUAL;
	XsdkDepthStencilState depth;
	xsdk_gpu_depth_stencil_state(&depth, &setting);
	xsdk_gpu_set_depth_stencil(&depth);
	xsdk_avatar_update(state.avatar, 1.0f / 60.0f);
	xsdk_avatar_draw(state.avatar, view_projection);
}

// Laid out for 1280x720 and scaled, as an interlaced output gives 640x480.
void draw(const State &state, uint32_t width, uint32_t height)
{
	const float x = static_cast<float>(width) / 1280.0f;
	const float y = static_cast<float>(height) / 720.0f;
	ImGui::GetStyle().FontSizeBase = 24.0f * std::min(x, y);
	ImGui::SetNextWindowPos(ImVec2(64 * x, 36 * y));
	ImGui::SetNextWindowSize(ImVec2(1152 * x, 648 * y));
	ImGui::Begin("probe", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
	ImGui::Text("Xtreme360: teste no console, kernel %u", XboxKrnlVersion->build);
	ImGui::Text("Imagem: %ux%u%s", static_cast<unsigned>(width), static_cast<unsigned>(height),
		width < 1280 ? " (use 720p ou 1080p no console)" : "");
	if (state.temperatures)
		ImGui::Text("Temperaturas: CPU %.0f, GPU %.0f, memoria %.0f, placa %.0f", state.temperatures->cpu,
			state.temperatures->gpu, state.temperatures->memory, state.temperatures->board);
	else
		ImGui::TextColored(RED, "Temperaturas: sem leitura valida");
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		if (i > 0)
			ImGui::SameLine(0, 20 * x);
		ImGui::TextColored(state.present[i] ? GREEN : ImVec4(0.55f, 0.6f, 0.58f, 1), "Controle %u: %04X",
			static_cast<unsigned>(i + 1), state.connected[i]);
	}
	for (const Storage &storage : state.storage)
		ImGui::Text("%s: %.1f GB livres de %.1f GB", storage.name, static_cast<double>(storage.free_bytes) / 1e9,
			static_cast<double>(storage.total_bytes) / 1e9);
	ImGui::Text("%s", state.times_text.c_str());
	ImGui::Dummy(ImVec2(0, 8 * y));
	ImGui::Text("%u jogos e apps encontrados", static_cast<unsigned>(state.library.games.size()));
	const size_t first = state.selected < ROWS ? 0 : state.selected - ROWS + 1;
	for (size_t i = first; i < std::min(state.library.games.size(), first + ROWS); i++) {
		const x360::Game &game = state.library.games[i];
		ImGui::TextColored(i == state.selected ? GREEN : ImVec4(0.95f, 0.96f, 0.96f, 1), "%s %s  (%s, %08X)",
			i == state.selected ? ">" : "  ", game.name.c_str(), kind_name(game.kind), static_cast<unsigned>(game.title_id));
	}
	ImGui::Dummy(ImVec2(0, 14 * y));
	if (!state.message.empty())
		ImGui::TextColored(state.message_good ? GREEN : RED, "%s", state.message.c_str());
	ImGui::Text("A abre   X carrega o plugin   Y mostra o avatar   Back sai");
	ImGui::End();
}

void start_worker(State &state)
{
	state.worker.emplace(LIBRARY_FILE, [] {
		const NTSTATUS moved = xsdk_thread_move(LIBRARY_THREAD);
		xsdk_log_write("probe: the library's thread is on %u (0x%08X)",
			static_cast<unsigned>(xsdk_thread_hardware_thread()), static_cast<unsigned>(moved));
	});
	state.scan_started = Clock::now();
	state.worker->scan({
		{ "hdd:/Games", "hdd:/Apps", "hdd:/tools", "usb:/Games", "usb:/Apps" },
		{ "hdd:/Content/0000000000000000" },
	});
}

// Brings the list up to date once the scan ends, with the same game still selected.
void take_scan(State &state)
{
	auto scanned = state.worker->take_scan();
	if (!scanned)
		return;
	const float scan_ms = milliseconds_since(state.scan_started);
	const Clock::time_point start = Clock::now();
	const std::string selected = state.selected < state.library.games.size() ? state.library.games[state.selected].path : "";
	state.library = x360::merge_library(std::move(*scanned), state.library);
	const auto &games = state.library.games;
	const auto same = std::find_if(games.begin(), games.end(), [&](const x360::Game &game) { return game.path == selected; });
	state.selected = same == games.end() ? 0 : static_cast<size_t>(same - games.begin());
	state.worker->save(state.library);
	xsdk_log_write("probe: %u games scanned in %.1f ms, merged in %.2f ms on the screen's thread",
		static_cast<unsigned>(games.size()), static_cast<double>(scan_ms), static_cast<double>(milliseconds_since(start)));
	for (const x360::Game &game : games)
		xsdk_log_write("probe: found %s, %s, %08X, %s", kind_name(game.kind), game.name.c_str(),
			static_cast<unsigned>(game.title_id), game.path.c_str());
}

void report_times(State &state)
{
	XsdkPresentStats stats;
	xsdk_present_stats(&stats);
	FrameTimes &times = state.times;
	const float cpu = times.cpu_total / static_cast<float>(times.frames);
	const float gpu = times.gpu_frames ? times.gpu_total / static_cast<float>(times.gpu_frames) : 0;
	char text[160];
	snprintf(text, sizeof text, "Quadro: CPU %.2f ms (pior %.2f), GPU %.2f ms (pior %.2f), %u atrasados em %u",
		static_cast<double>(cpu), static_cast<double>(times.cpu_worst), static_cast<double>(gpu),
		static_cast<double>(times.gpu_worst), static_cast<unsigned>(stats.missed - times.missed),
		static_cast<unsigned>(times.frames));
	state.times_text = text;
	xsdk_log_write("probe: %s", text);
	times = {};
	times.missed = stats.missed;
}

// Runs until a game is chosen, which it returns, or null to leave.
const x360::Game *run(State &state, uint32_t width, uint32_t height)
{
	// The GPU's clock before and after a frame, read once the frame is surely done.
	constexpr uint32_t FRAMES = 4;
	constexpr uint32_t WORDS = 2 * XSDK_GPU_CLOCK_WORDS;
	constexpr float GPU_CLOCKS_PER_MS = 498750.0f;
	static volatile uint32_t *const clocks = xsdk_gpu_alloc(FRAMES * WORDS * sizeof(uint32_t));
	FrameTimes &times = state.times;
	for (uint32_t frame = 0;; frame++) {
		const Clock::time_point start = Clock::now();
		if (!read_input(state))
			return nullptr;
		if (state.start)
			return state.start;
		take_scan(state);
		if (state.load_avatar) {
			state.load_avatar = false;
			load_avatar(state);
		}
		if (frame % TEMPERATURE_FRAMES == 0)
			state.temperatures = read_temperatures();

		ImGui_ImplXsdk_NewFrame(width, height);
		ImGui::NewFrame();
		draw(state, width, height);
		ImGui::Render();
		float cpu = milliseconds_since(start);
		uint32_t address = 0;
		const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("probe: xsdk_present_begin failed: 0x%08X", static_cast<unsigned>(status));
			return nullptr;
		}
		const Clock::time_point submit = Clock::now();
		volatile uint32_t *const words = clocks ? clocks + frame % FRAMES * WORDS : nullptr;
		if (words && frame >= FRAMES) {
			const uint64_t taken = xsdk_gpu_clock_value(words + XSDK_GPU_CLOCK_WORDS) - xsdk_gpu_clock_value(words);
			const float gpu = static_cast<float>(taken) / GPU_CLOCKS_PER_MS;
			times.gpu_total += gpu;
			times.gpu_worst = std::max(times.gpu_worst, gpu);
			times.gpu_frames++;
		}
		if (words)
			xsdk_gpu_write_clock(xsdk_gpu_address(words), true);
		xsdk_gpu_set_target(width, height);
		if (state.avatar)
			draw_avatar(state);
		ImGui_ImplXsdk_RenderDrawData(ImGui::GetDrawData());
		xsdk_gpu_resolve(address, width, height, CLEAR_ARGB);
		if (words)
			xsdk_gpu_write_clock(xsdk_gpu_address(words + XSDK_GPU_CLOCK_WORDS), true);
		xsdk_present_end();

		cpu += milliseconds_since(submit);
		times.cpu_total += cpu;
		times.cpu_worst = std::max(times.cpu_worst, cpu);
		if (++times.frames == REPORT_FRAMES)
			report_times(state);
	}
}

} // namespace

int main()
{
	const Clock::time_point opened = Clock::now();
	State state;
	xsdk_log_write("probe: running from %s", own_folder().c_str());
	state.library = x360::parse_library(x360::load_file(LIBRARY_FILE, x360::LIBRARY_BYTES_MAX));
	xsdk_log_write("probe: %u games from the saved library in %.1f ms", static_cast<unsigned>(state.library.games.size()),
		static_cast<double>(milliseconds_since(opened)));
	start_worker(state);
	state.storage = list_storage();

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
	xsdk_gpu_set_depth_clear(1.0f, 0);
	xsdk_log_write("probe: drawing at %ux%u", static_cast<unsigned>(width), static_cast<unsigned>(height));
	if (!ImGui_ImplXsdk_Init()) {
		xsdk_log_write("probe: ImGui_ImplXsdk_Init failed");
		return 1;
	}

	xsdk_log_write("probe: ready to draw after %.0f ms", static_cast<double>(milliseconds_since(opened)));

	// A launch returns only if it failed; then the reason shows and the list goes on.
	while (const x360::Game *const game = run(state, width, height)) {
		state.start = nullptr;
		// The game gets the whole console: the scan stops, and the library's last save ends first.
		state.worker.reset();
		// So every launch also shows whether the plugin outlives it.
		const std::string error = load_pad_plugin();
		xsdk_log_write("probe: plugin before the launch: %s", error.empty() ? "loaded" : error.c_str());
		state.message = game->kind == x360::GameKind::Folder ? launch_xex(game->path)
			: launch_package(game->path, game->title_id == TEST_GAME);
		state.message_good = false;
		xsdk_log_write("probe: %s: %s", game->name.c_str(), state.message.c_str());
		start_worker(state);
	}
	ImGui_ImplXsdk_Shutdown();
	ImGui::DestroyContext();
	return 0;
}
