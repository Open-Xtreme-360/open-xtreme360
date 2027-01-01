// SPDX-License-Identifier: GPL-3.0-or-later
// Checks on the console what the launcher depends on, before the launcher itself is built: drawing, controllers,
// temperatures, finding games, starting a .xex, mounting and starting a package, and a plugin that outlives the title.

#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "core/file.h"
#include "core/library.h"
#include "core/library_worker.h"
#include "core/navigation.h"
#include "core/storage_check.h"
#include "imgui.h"
#include "imgui_impl_xsdk.h"
#include "platform/xbox/console.h"
#include "services/ftp.h"
#include "xsdk/avatar.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/net.h"
#include "xsdk/present.h"
#include "xsdk/texture.h"
#include "xsdk/thread.h"

// As large as they go, for the FTP server's transfers.
const XsdkNetworkLimits xsdk_network_limits = { .stream_sockets = 0, .datagram_sockets = 0, .receive_kb = 63, .send_kb = 63 };

namespace {

// tools/make_god.py's package of src/probe/game.cpp.
constexpr uint32_t TEST_GAME = 0x58334754;
constexpr uint32_t BEGIN_TIMEOUT_MS = 5000;
constexpr uint32_t CLEAR_ARGB = 0xFF151918;
constexpr uint32_t CONTROLLERS = 4;
constexpr uint32_t AVATAR_WIDTH = 512;
constexpr uint32_t AVATAR_HEIGHT = 720;
constexpr uint32_t TEMPERATURE_FRAMES = 120;
constexpr size_t ROWS = 6;
constexpr uint32_t REPORT_FRAMES = 600;
constexpr uint32_t FTP_TEXT_FRAMES = 30;
// The screen's thread starts on hardware thread 0. The library's gets the third core, which nothing else uses.
constexpr uint32_t LIBRARY_THREAD = 4;
// The FTP server's threads share the second core.
constexpr uint32_t FTP_THREAD = 2;
constexpr char ACCOUNT_FILE[] = "game:/ftp.json";
constexpr char LIBRARY_FILE[] = "game:/library.json";
constexpr char INTERNAL_CHECK[] = "xtmu:/Xtreme360/check";
constexpr char HARD_DRIVE_CHECK[] = "hdd:/Xtreme360/check";
constexpr uint64_t CHECK_BYTES = 64 * 1024 * 1024;
// Wherever it is, on the hard drive or the internal memory, the launcher's folder holds only the launcher.
constexpr char HARD_DRIVE_INSTALL[] = "hdd:/Xtreme360/default.xex";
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
	std::optional<x360::StorageChecker> checker;
	Clock::time_point check_started;
	bool bad_memory = false;
	FrameTimes times;
	std::string times_text;
	x360::Navigation navigation;
	x360::FtpAccount account;
	std::optional<x360::FtpServer> ftp;
	std::string ftp_text;
	bool internal_memory = false;
	uint32_t width = 0, height = 0;
	bool full_hd = false;
	XsdkTexture avatar_picture = {};
	size_t selected = 0;
	std::optional<Temperatures> temperatures;
	std::vector<Storage> storage;
	std::string message;
	bool message_good = true;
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
	case x360::GameKind::Rom: return "ROM";
	case x360::GameKind::Classic: return "Xbox";
	}
	return "";
}

std::string load_pad_plugin()
{
	return load_plugin(PLUGIN_FILE, (own_folder() + "\\" + PLUGIN_FILE).c_str());
}

// Set by SITE RESTART, which has a new version of this app start without anyone at the console.
std::atomic<bool> restart = false;
// Set by SITE HDD before restart: the copy on the hard drive starts instead of this one.
std::atomic<bool> start_hard_drive = false;
// Set by SITE 720, SITE 1080 and SITE SHOT, and read by the screen's thread.
std::atomic<bool> want_full_hd = false;
std::atomic<bool> want_shot = false;
// Set by SITE CHECK and SITE CHECK HDD: 1 checks the internal memory, 2 the hard drive.
std::atomic<int> want_check = 0;

// The account's file, or a new one with a password only the screen shows.
void load_account(State &state)
{
	if (const auto account = x360::parse_ftp_account(x360::load_file(ACCOUNT_FILE, 4096))) {
		state.account = *account;
		return;
	}
	uint64_t random = 0;
	if (getentropy(&random, sizeof random) != 0) {
		xsdk_log_write("probe: no random numbers, so no FTP");
		return;
	}
	char password[16];
	snprintf(password, sizeof password, "%08u", static_cast<unsigned>(random % 100000000));
	state.account = { "xtreme", password };
	if (!x360::save_file(ACCOUNT_FILE, x360::write_ftp_account(state.account)))
		xsdk_log_write("probe: saving the FTP account failed");
}

void start_ftp(State &state)
{
	if (state.account.password.empty())
		return;
	x360::FtpSettings settings;
	settings.account = state.account;
	settings.drives = { { "Hdd1", "hdd:/" }, { "Usb0", "usb0:/" }, { "Usb1", "usb1:/" }, { "Usb2", "usb2:/" } };
	if (state.internal_memory)
		settings.drives.push_back({ "OnBoardMU", "xtmu:/" });
	settings.on_thread = [] { (void)xsdk_thread_move(FTP_THREAD); };
	settings.site = [](std::string_view command) -> std::optional<std::string> {
		if (command == "RESTART")
			restart = true;
		else if (struct stat info; command == "HDD" && stat(HARD_DRIVE_INSTALL, &info) == 0)
			start_hard_drive = restart = true;
		else if (command == "CHECK" || command == "CHECK HDD")
			want_check = command == "CHECK" ? 1 : 2;
		else if (command == "SHOT")
			want_shot = true;
		else if (command == "720" || command == "1080")
			want_full_hd = command == "1080";
		else
			return std::nullopt;
		return "OK";
	};
	settings.on_transfer = [](const x360::FtpTransfer &transfer) {
		uint32_t link = 0;
		(void)xsdk_net_link(&link);
		xsdk_log_write("probe: FTP %s %u KB in %u ms, %u of them the disk's%s, wired link %02X", transfer.upload ? "got" : "sent",
			static_cast<unsigned>(transfer.bytes >> 10), static_cast<unsigned>(transfer.total_ms),
			static_cast<unsigned>(transfer.disk_ms), transfer.complete ? "" : ", cut", static_cast<unsigned>(link));
	};
	state.ftp.emplace(std::move(settings));
}

void update_ftp_text(State &state)
{
	if (!state.ftp) {
		state.ftp_text = "FTP desligado (Start liga)";
		return;
	}
	in_addr address = {};
	char ip[INET_ADDRSTRLEN] = "";
	if (!state.ftp->listening() || xsdk_net_address(&address) != 0 || !inet_ntop(AF_INET, &address, ip, sizeof ip)) {
		state.ftp_text = "FTP: esperando a rede";
		return;
	}
	char text[200];
	snprintf(text, sizeof text, "FTP: %s  usuario %s  senha %s  (%u conectados, recebeu %u MB)", ip, state.account.user.c_str(),
		state.account.password.c_str(), static_cast<unsigned>(state.ftp->clients()),
		static_cast<unsigned>(state.ftp->bytes_received() >> 20));
	state.ftp_text = text;
}

// Returns false to leave.
bool read_input(State &state)
{
	x360::PadState pad;
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		INPUT_STATE input = {};
		state.present[i] = XamInputGetState(i, 0, &input) == ERROR_SUCCESS;
		state.connected[i] = state.present[i] ? input.gamepad.buttons : 0;
		pad.buttons |= state.connected[i];
		const auto larger = [](int16_t a, int16_t b) { return std::abs(int{ a }) > std::abs(int{ b }) ? a : b; };
		if (state.present[i]) {
			pad.left_x = larger(input.gamepad.thumb_lx, pad.left_x);
			pad.left_y = larger(input.gamepad.thumb_ly, pad.left_y);
			pad.right_x = larger(input.gamepad.thumb_rx, pad.right_x);
			pad.right_y = larger(input.gamepad.thumb_ry, pad.right_y);
		}
	}
	const uint16_t pressed = state.navigation.update(pad, static_cast<uint32_t>(
		std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count()));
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
	if (pressed & INPUT_GAMEPAD_START) {
		if (state.ftp)
			state.ftp.reset();
		else
			start_ftp(state);
		update_ftp_text(state);
	}
	if (pressed & INPUT_GAMEPAD_RIGHT_SHOULDER)
		want_full_hd = !want_full_hd;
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

// Into a picture of its own, as at 1920x1080 the screen leaves eDRAM no room for depth.
void draw_avatar(State &state)
{
	XsdkTexture &picture = state.avatar_picture;
	if (!picture.size_bytes && !NT_SUCCESS(xsdk_texture_create(&picture, XSDK_FORMAT_A8R8G8B8, AVATAR_WIDTH, AVATAR_HEIGHT, 1, true))) {
		picture = {};
		return;
	}
	// Twice: the first copy is only for the clear after it, as the screen's colour was where the depth goes.
	xsdk_gpu_set_resolve_clears(true, true);
	xsdk_gpu_set_target(AVATAR_WIDTH, AVATAR_HEIGHT);
	xsdk_gpu_resolve_texture(&picture, 0);
	xsdk_gpu_set_target(AVATAR_WIDTH, AVATAR_HEIGHT);
	const float eye[3] = { 0.0f, 1.2f, 4.6f };
	const float target[3] = { 0.0f, 0.85f, 0.0f };
	float view_projection[16];
	xsdk_avatar_camera(view_projection, eye, target, 0.5f,
		static_cast<float>(AVATAR_WIDTH) / static_cast<float>(AVATAR_HEIGHT), 0.1f, 30.0f);
	XsdkDepthStencil setting = {};
	setting.depth_test = true;
	setting.depth_write = true;
	setting.depth_compare = XSDK_COMPARE_LESS_EQUAL;
	XsdkDepthStencilState depth;
	xsdk_gpu_depth_stencil_state(&depth, &setting);
	xsdk_gpu_set_depth_stencil(&depth);
	xsdk_avatar_update(state.avatar, 1.0f / 60.0f);
	xsdk_avatar_draw(state.avatar, view_projection);
	xsdk_gpu_resolve_texture(&picture, 0);
}

// Laid out for 1280x720 and scaled, as an interlaced output gives 640x480.
void draw(const State &state, uint32_t width, uint32_t height)
{
	const float x = static_cast<float>(width) / 1280.0f;
	const float y = static_cast<float>(height) / 720.0f;
	ImGui::GetStyle().FontSizeBase = 24.0f * std::min(x, y);
	ImGui::SetNextWindowPos(ImVec2(64 * x, 36 * y));
	ImGui::SetNextWindowSize(ImVec2(1152 * x, 648 * y));
	ImDrawList *const back = ImGui::GetBackgroundDrawList();
	back->AddRectFilled(ImVec2(0, 0), ImVec2(1280 * x, 720 * y), IM_COL32(0x15, 0x19, 0x18, 0xFF));
	if (state.avatar && state.avatar_picture.size_bytes)
		back->AddImage(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&state.avatar_picture)), ImVec2(740 * x, 0),
			ImVec2((740 + 512) * x, 720 * y));
	ImGui::Begin("probe", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
	ImGui::Text("Xtreme360: teste no console, kernel %u", XboxKrnlVersion->build);
	ImGui::Text("Imagem: %ux%u%s", static_cast<unsigned>(width), static_cast<unsigned>(height),
		width < 1280 ? " (use 720p ou 1080p no console)" : "  (RB troca entre 720p e Full HD)");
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
	if (state.checker)
		ImGui::Text("Verificando a memoria...");
	else if (state.bad_memory)
		ImGui::TextColored(RED, "A memoria interna esta com defeito. Salve seus jogos no HD.");
	ImGui::Text("%s", state.times_text.c_str());
	ImGui::TextColored(state.ftp ? GREEN : ImVec4(0.55f, 0.6f, 0.58f, 1), "%s", state.ftp_text.c_str());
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
	ImGui::Text("A abre   X carrega o plugin   Y mostra o avatar   Start liga ou desliga o FTP   Back sai");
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
		{ "hdd:/Games", "hdd:/Apps", "hdd:/Emulators", "hdd:/tools", "usb:/Games", "usb:/Apps" },
		{ "hdd:/Content/0000000000000000" },
	});
}

// On the library's processor, as both work with the disk.
void check_storage(State &state)
{
	if (const int wanted = want_check.exchange(0); wanted && !state.checker) {
		state.check_started = Clock::now();
		state.checker.emplace(wanted == 1 ? INTERNAL_CHECK : HARD_DRIVE_CHECK, CHECK_BYTES,
			[] { (void)xsdk_thread_move(LIBRARY_THREAD); });
	}
	const auto check = state.checker ? state.checker->result() : std::nullopt;
	if (!check)
		return;
	xsdk_log_write("probe: storage check: %u MB in %.0f ms, %u bad files%s", static_cast<unsigned>(check->bytes >> 20),
		static_cast<double>(milliseconds_since(state.check_started)), static_cast<unsigned>(check->bad_files),
		check->complete ? "" : ", cut short");
	state.checker.reset();
	state.bad_memory = x360::has_bad_storage(INTERNAL_CHECK);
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

// Opens the display at the size wanted, closing it first if it's open.
bool open_display(State &state)
{
	xsdk_present_close();
	state.full_hd = want_full_hd;
	const NTSTATUS status = xsdk_present_open(state.full_hd ? XSDK_DISPLAY_1080P : XSDK_DISPLAY_720P, 2, 1, &state.width, &state.height);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("probe: opening the display failed: 0x%08X", static_cast<unsigned>(status));
		return false;
	}
	state.times = {};
	xsdk_log_write("probe: drawing at %ux%u", static_cast<unsigned>(state.width), static_cast<unsigned>(state.height));
	return true;
}

// The frame that was just queued, as a .tga, to check the drawing from a PC.
void save_shot(uint32_t address, uint32_t width, uint32_t height)
{
	XsdkTexture frame;
	if (!NT_SUCCESS(xsdk_gpu_wait(xsdk_gpu_fence(), BEGIN_TIMEOUT_MS))
		|| !NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, width, height, 1, true)))
		return;
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	constexpr uint32_t ROWS_AT_ONCE = 32;
	std::vector<uint8_t> rows(size_t{ width } * 4 * ROWS_AT_ONCE);
	const uint8_t header[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<uint8_t>(width), static_cast<uint8_t>(width >> 8),
		static_cast<uint8_t>(height), static_cast<uint8_t>(height >> 8), 32, 0x28 };
	FILE *const file = fopen("hdd:/xtreme360-shot.tga", "wb");
	if (!file)
		return;
	fwrite(header, 1, sizeof header, file);
	for (uint32_t y = 0; y < height; y += ROWS_AT_ONCE) {
		const uint32_t count = std::min(ROWS_AT_ONCE, height - y);
		xsdk_texture_download_rows(&frame, 0, y, count, rows.data(), width * 4);
		fwrite(rows.data(), 1, size_t{ width } * 4 * count, file);
	}
	const bool closed = fclose(file) == 0;
	xsdk_log_write("probe: shot %s", closed ? "saved" : "failed");
}

// Runs until a game is chosen, which it returns, or null to leave.
const x360::Game *run(State &state)
{
	// The GPU's clock before and after a frame, read once the frame is surely done.
	constexpr uint32_t FRAMES = 4;
	constexpr uint32_t WORDS = 2 * XSDK_GPU_CLOCK_WORDS;
	constexpr float GPU_CLOCKS_PER_MS = 498750.0f;
	static volatile uint32_t *const clocks = xsdk_gpu_alloc(FRAMES * WORDS * sizeof(uint32_t));
	FrameTimes &times = state.times;
	for (uint32_t frame = 0;; frame++) {
		const Clock::time_point start = Clock::now();
		if (!read_input(state) || restart.load(std::memory_order_relaxed))
			return nullptr;
		if (state.start)
			return state.start;
		take_scan(state);
		check_storage(state);
		if (state.load_avatar) {
			state.load_avatar = false;
			load_avatar(state);
		}
		if (frame % TEMPERATURE_FRAMES == 0)
			state.temperatures = read_temperatures();
		if (frame % FTP_TEXT_FRAMES == 0)
			update_ftp_text(state);

		if (state.full_hd != want_full_hd && !open_display(state))
			return nullptr;
		const uint32_t width = state.width;
		const uint32_t height = state.height;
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
		if (state.avatar)
			draw_avatar(state);
		// Only colour, which is all that fits at 1920x1080, and all that the screen needs.
		xsdk_gpu_set_resolve_clears(true, false);
		xsdk_gpu_set_target_at(width, height, 0, 0);
		ImGui_ImplXsdk_RenderDrawData(ImGui::GetDrawData());
		xsdk_gpu_resolve(address, width, height, CLEAR_ARGB);
		if (words)
			xsdk_gpu_write_clock(xsdk_gpu_address(words + XSDK_GPU_CLOCK_WORDS), true);
		xsdk_present_end();
		if (want_shot.exchange(false))
			save_shot(address, width, height);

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
	state.internal_memory = mount_internal_memory();
	state.bad_memory = x360::has_bad_storage(INTERNAL_CHECK);
	load_account(state);
	start_ftp(state);

	const NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("probe: opening the GPU failed: 0x%08X", static_cast<unsigned>(status));
		return 1;
	}
	if (!open_display(state))
		return 1;
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	xsdk_gpu_set_depth_clear(1.0f, 0);
	if (!ImGui_ImplXsdk_Init()) {
		xsdk_log_write("probe: ImGui_ImplXsdk_Init failed");
		return 1;
	}

	xsdk_log_write("probe: ready to draw after %.0f ms", static_cast<double>(milliseconds_since(opened)));

	// A launch returns only if it failed; then the reason shows and the list goes on.
	while (const x360::Game *const game = run(state)) {
		state.start = nullptr;
		// The game gets the whole console: the scan stops, and the library's last save ends first.
		state.worker.reset();
		state.checker.reset();
		const bool serving = state.ftp.has_value();
		state.ftp.reset();
		// So every launch also shows whether the plugin outlives it.
		const std::string error = load_pad_plugin();
		xsdk_log_write("probe: plugin before the launch: %s", error.empty() ? "loaded" : error.c_str());
		state.message = game->kind == x360::GameKind::Folder ? launch_xex(game->path)
			: launch_package(game->path, game->title_id == TEST_GAME);
		state.message_good = false;
		xsdk_log_write("probe: %s: %s", game->name.c_str(), state.message.c_str());
		start_worker(state);
		if (serving)
			start_ftp(state);
	}
	state.worker.reset();
	state.checker.reset();
	state.ftp.reset();
	if (restart) {
		xsdk_log_write("probe: starting again");
		xsdk_log_write("probe: %s", launch_xex(start_hard_drive ? HARD_DRIVE_INSTALL : ExLoadedImageName).c_str());
	}
	ImGui_ImplXsdk_Shutdown();
	ImGui::DestroyContext();
	return 0;
}
