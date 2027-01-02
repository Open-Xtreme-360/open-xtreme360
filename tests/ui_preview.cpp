// SPDX-License-Identifier: GPL-3.0-or-later
// Presses buttons at random to see that the screens hold. With a folder it draws them there instead, as .tga files: all
// of them, or only those named after it. The texts are in Portuguese, or in English with --en after the folder.
// With --costs and a file, it also compares what each screen costs with the file; with --save after it, it writes the file.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "core/pin.h"
#include "core/file.h"
#include "core/navigation.h"
#include "core/picture.h"
#include "demo_art.h"
#include "imgui_internal.h"
#include "ui/assets.h"
#include "pad/models.h"
#include "screen_cost.h"
#include "ui/interface.h"
#include "ui/keyboard.h"

using namespace x360;

static int failures;
#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

struct Picture {
	int width, height;
	std::vector<float> rgb = std::vector<float>(static_cast<size_t>(width * height * 3));
};

static void update_textures(ImDrawData *data)
{
	for (ImTextureData *const texture : *data->Textures) {
		if (texture->Status == ImTextureStatus_WantDestroy) {
			texture->SetTexID(ImTextureID_Invalid);
			texture->SetStatus(ImTextureStatus_Destroyed);
		} else if (texture->Status != ImTextureStatus_OK) {
			CHECK(texture->Format == ImTextureFormat_RGBA32 || texture->Format == ImTextureFormat_Alpha8);
			texture->SetTexID(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture)));
			texture->SetStatus(ImTextureStatus_OK);
		}
	}
}

static float cross(ImVec2 a, ImVec2 b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); }

static void triangle(Picture &picture, const ImVec4 &clip, ImTextureData &texture, const ImDrawVert &a, const ImDrawVert &b,
	const ImDrawVert &c)
{
	const float area = cross(a.pos, b.pos, c.pos.x, c.pos.y);
	if (area == 0)
		return;
	const int left = std::max({ 0, static_cast<int>(clip.x), static_cast<int>(std::min({ a.pos.x, b.pos.x, c.pos.x })) });
	const int top = std::max({ 0, static_cast<int>(clip.y), static_cast<int>(std::min({ a.pos.y, b.pos.y, c.pos.y })) });
	const int right = std::min({ picture.width, static_cast<int>(clip.z), static_cast<int>(std::max({ a.pos.x, b.pos.x, c.pos.x })) + 1 });
	const int bottom = std::min({ picture.height, static_cast<int>(clip.w), static_cast<int>(std::max({ a.pos.y, b.pos.y, c.pos.y })) + 1 });
	const auto inside = [area](float edge, ImVec2 from, ImVec2 to) {
		// A pixel on the edge two triangles share is drawn by one of them.
		const float dx = (to.x - from.x) * area, dy = (to.y - from.y) * area;
		return edge * area > 0 || (edge == 0 && (dy < 0 || (dy == 0 && dx > 0)));
	};
	const auto channel = [](ImU32 color, int i) { return static_cast<float>(color >> (8 * i) & 0xFF); };
	for (int y = top; y < bottom; y++) {
		for (int x = left; x < right; x++) {
			const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
			const float wa = cross(b.pos, c.pos, px, py), wb = cross(c.pos, a.pos, px, py), wc = cross(a.pos, b.pos, px, py);
			if (!inside(wa, b.pos, c.pos) || !inside(wb, c.pos, a.pos) || !inside(wc, a.pos, b.pos))
				continue;
			const float u = (wa * a.uv.x + wb * b.uv.x + wc * c.uv.x) / area * static_cast<float>(texture.Width) - 0.5f;
			const float v = (wa * a.uv.y + wb * b.uv.y + wc * c.uv.y) / area * static_cast<float>(texture.Height) - 0.5f;
			const float fu = u - std::floor(u), fv = v - std::floor(v);
			float texel[4] = {};
			for (int i = 0; i < 4; i++) {
				const int tx = std::clamp(static_cast<int>(std::floor(u)) + (i & 1), 0, texture.Width - 1);
				const int ty = std::clamp(static_cast<int>(std::floor(v)) + (i >> 1), 0, texture.Height - 1);
				const float share = (i & 1 ? fu : 1 - fu) * (i >> 1 ? fv : 1 - fv);
				const void *const dot = texture.GetPixelsAt(tx, ty);
				const ImU32 color = texture.Format == ImTextureFormat_Alpha8 ? IM_COL32(255, 255, 255, *static_cast<const uint8_t *>(dot)) : *static_cast<const ImU32 *>(dot);
				for (int j = 0; j < 4; j++)
					texel[j] += share * channel(color, j) / 255.0f;
			}
			float color[4];
			for (int i = 0; i < 4; i++)
				color[i] = texel[i] * (wa * channel(a.col, i) + wb * channel(b.col, i) + wc * channel(c.col, i)) / area;
			for (int i = 0; i < 3; i++) {
				float &out = picture.rgb[static_cast<size_t>((y * picture.width + x) * 3 + i)];
				out += (color[i] - out) * color[3] / 255.0f;
			}
		}
	}
}

static void frame(Interface &interface, const Status &status, Picture &picture, float seconds, bool draw)
{
	ImGui::GetIO().DisplaySize = { static_cast<float>(picture.width), static_cast<float>(picture.height) };
	ImGui::GetIO().DeltaTime = seconds;
	ImGui::NewFrame();
	interface.draw(status, static_cast<float>(picture.width), seconds);
	ImGui::Render();
	ImDrawData *const data = ImGui::GetDrawData();
	update_textures(data);
	if (!draw)
		return;
	for (const ImDrawList *const list : data->CmdLists) {
		for (const ImDrawCmd &command : list->CmdBuffer) {
			auto &texture = *reinterpret_cast<ImTextureData *>(static_cast<intptr_t>(command.GetTexID()));
			const ImDrawIdx *const index = &list->IdxBuffer[static_cast<int>(command.IdxOffset)];
			const ImDrawVert *const vertex = &list->VtxBuffer[static_cast<int>(command.VtxOffset)];
			for (unsigned i = 0; i < command.ElemCount; i += 3)
				triangle(picture, command.ClipRect, texture, vertex[index[i]], vertex[index[i + 1]], vertex[index[i + 2]]);
		}
	}
}

static void save(const Picture &picture, const std::string &path)
{
	std::vector<uint8_t> data = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<uint8_t>(picture.width),
		static_cast<uint8_t>(picture.width >> 8), static_cast<uint8_t>(picture.height), static_cast<uint8_t>(picture.height >> 8), 24, 0x20 };
	for (size_t i = 0; i < picture.rgb.size(); i += 3)
		for (int j = 2; j >= 0; j--)
			data.push_back(static_cast<uint8_t>(std::clamp(picture.rgb[i + static_cast<size_t>(j)] + 0.5f, 0.0f, 255.0f)));
	FILE *const file = fopen(path.c_str(), "wb");
	CHECK(file && fwrite(data.data(), 1, data.size(), file) == data.size());
	if (file)
		fclose(file);
}

static bool english;

// A picture from a file, kept until the end.
static std::optional<ImTextureRef> picture_in(const std::string &path, Art art)
{
	static std::map<std::string, ImTextureData *> textures;
	ImTextureData *&texture = textures[path];
	if (!texture) {
		std::ifstream file(path, std::ios::binary);
		const std::string bytes(std::istreambuf_iterator<char>(file), {});
		const Bytes data(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
		const std::optional<Image> image = art == Art::Wide ? make_wide(data) : make_cover(data);
		if (!image)
			return std::nullopt;
		texture = IM_NEW(ImTextureData)();
		texture->Create(ImTextureFormat_RGBA32, image->width, image->height);
		for (size_t i = 0; i < image->pixels.size(); i++) {
			const uint32_t pixel = image->pixels[i];
			reinterpret_cast<ImU32 *>(texture->Pixels)[i] = IM_COL32(pixel >> 16 & 0xFF, pixel >> 8 & 0xFF, pixel & 0xFF, 255);
		}
		texture->SetStatus(ImTextureStatus_WantCreate);
		ImGui::RegisterUserTexture(texture);
	}
	return texture->GetTexRef();
}

static std::optional<ImTextureRef> free_banner()
{
	const std::string_view file = assets::free_games();
	const auto image = make_plain({ reinterpret_cast<const uint8_t *>(file.data()), file.size() });
	if (!image)
		return std::nullopt;
	ImTextureData *const texture = IM_NEW(ImTextureData)();
	texture->Create(ImTextureFormat_RGBA32, image->width, image->height);
	for (size_t i = 0; i < image->pixels.size(); i++) {
		const uint32_t pixel = image->pixels[i];
		reinterpret_cast<uint32_t *>(texture->GetPixels())[i] = (pixel & 0xFF00FF00) | (pixel >> 16 & 0xFF) | (pixel & 0xFF) << 16;
	}
	texture->SetStatus(ImTextureStatus_WantCreate);
	ImGui::RegisterUserTexture(texture);
	return texture->GetTexRef();
}

static std::vector<Game> make_library(size_t games, size_t apps)
{
	constexpr size_t COUNT = 11;
	const char *const PORTUGUESE[COUNT] = { "Vale dos Ventos", "Neon Rali", "Maré Alta", "Órbita 9", "Fortaleza", "Pista Livre",
		"Bosque Fundo: Edição Completa do Ano", "Última Torre", "Areia Quente", "Gelo Fino", "Cidade Baixa" };
	const char *const ENGLISH[COUNT] = { "Valley of Winds", "Neon Rally", "High Tide", "Orbit 9", "Stronghold", "Open Track",
		"Deep Woods: Game of the Year Edition", "Last Tower", "Hot Sands", "Thin Ice", "Lower City" };
	const char *const *const names = english ? ENGLISH : PORTUGUESE;
	std::vector<Game> library;
	for (size_t i = 0; i < games + apps; i++) {
		Game game;
		game.name = names[i % COUNT];
		if (i >= COUNT)
			game.name += " " + std::to_string(i / COUNT + 1);
		game.path = (i < games ? "hdd:/Games/" : "hdd:/Emulators/") + std::to_string(i) + "/default.xex";
		game.kids = i < games && i % 3 == 0;
		game.title_id = static_cast<uint32_t>(i * 7919);
		game.last_played = i < 5 ? 1798750000 - static_cast<int64_t>(i) * 40000 : 0;
		game.play_minutes = i < 5 ? static_cast<uint32_t>(1100 - i * 260) : 0;
		game.size_bytes = i % 4 == 3 ? 0 : 6'200'000'000 - i % 19 * 311'000'000;
		game.favorite = i % 5 == 1;
		game.kind = static_cast<GameKind>(i % 4);
		if (game.kind == GameKind::Rom)
			game.system = "NES";
		library.push_back(game);
	}
	return library;
}

int main(int argc, char **argv)
{
	const bool costs_wanted = argc > 2 && std::string_view(argv[1]) == "--costs", save_costs = costs_wanted && argc > 3;
	const std::string folder = argc > 1 && !costs_wanted ? argv[1] : "";
	ScreenCosts costs(costs_wanted ? argv[2] : "");
	english = argc > 2 && std::string_view(argv[2]) == "--en";
	char **const wanted_names = argv + std::min(argc, costs_wanted ? argc : english ? 3 : 2);
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
	Canvas::load_fonts();

	Status status;
	status.clock = "21:40";
	status.disc = DiscDrive::Disc;
	status.now = 1798750000;
	status.profile = english ? "Player 1" : "Jogador 1";
	status.heat = Heat{ 58.4f, 55.1f, 49 };
	status.memory_total = 512u << 20;
	status.memory_used = 214u << 20;
	status.version = "0.0.4 beta";
	status.ftp_address = "192.168.0.10";
	status.ftp_user = "xtreme";
	status.ftp_password = "12345678";
	bool covers = true;
	status.art = [&](const Game &game, Art art) {
		// One plug-in with pictures, beside those with none.
		if (game.path.starts_with(PLUGINS_FOLDER))
			return game.path.contains("controllers") ? std::nullopt : std::optional(drawn_cover(game.path.contains("browser") ? 1 : 3));
		return covers && art == Art::Cover ? std::optional(drawn_cover(game.title_id || !game.server ? game.title_id / 7919 : static_cast<uint32_t>(game.name.size()))) : std::nullopt;
	};
	status.blurred_art = [&](const Game &game) {
		return covers && !game.path.starts_with(PLUGINS_FOLDER) ? std::optional(blurred_cover(game.title_id || !game.server ? game.title_id / 7919 : static_cast<uint32_t>(game.name.size()))) : std::nullopt;
	};
	status.pads = { { .name = "Xbox 360", .buttons = BUTTON_A, .left_x = 20000 } };
	std::vector<Drive> drives = {
		{ Drive::Internal, 0, "xtmu:/", 3'400'000'000, 3'200'000'000 },
		{ Drive::HardDrive, 0, "hdd:/", 500'000'000'000, 412'000'000'000 },
		{ Drive::Usb, 1, "usb0:/", 32'000'000'000, 2'100'000'000 },
	};
	const auto languages = [] {
		return std::vector<LanguageFile>{ { "en", parse_language(assets::lang_en()) }, { "pt-BR", parse_language(assets::lang_pt_br()) }, { "es", parse_language(assets::lang_es()) } };
	};
	// Stands in for the launcher: whatever's asked for arrives.
	const auto answer = [&](Interface &interface, const Request &request) {
		if (request.try_covers || request.look_for_covers) {
			CoversState state = CoversState::Works;
			for (const std::string &address : interface.settings().covers)
				interface.set_covers_state(address, std::exchange(state, CoversState::Silent));
		}
		for (const auto &[side, path] : request.list)
			interface.set_folder(side, path, { { "Content", true, 0 }, { "Games", true, 0 }, { "Xtreme360", true, 0 }, { "launch.ini", false, 12728 } });
		if (!request.find.empty()) {
			std::vector<Game> found = make_library(3, 0);
			for (Game &game : found) {
				game.path.replace(0, 5, request.find);
				game.name += game.title_id ? " II" : "";
			}
			interface.set_found(request.find, std::move(found));
		}
	};
	UpdateStatus shown_update;
	const auto plugin = [](const char *id, const char *version, const char *en, const char *pt, const char *note_en, const char *note_pt, uint64_t bytes) {
		Plugin made;
		made.id = id;
		made.version = version;
		made.author = "Xtreme360";
		made.license = "GPL-2.0";
		made.names = { { "en", en }, { "pt-BR", pt } };
		made.notes = { { "en", note_en }, { "pt-BR", note_pt } };
		made.files = { { "default.xex", "", bytes } };
		if (std::string_view(id) == "browser")
			made.program = "default.xex";
		if (std::string_view(id) == "emulators")
			made.steps = { { "en", { "Turn it on.", "Put your games in Roms, in a folder for each system.", "Press both sticks in for the menu." } },
				{ "pt-BR", { "Ligue.", "Ponha seus jogos em Roms, uma pasta por sistema.", "Aperte os dois analógicos para o menu." } } };
		else
			made.steps = { { "en", { "Turn it on, and open it in Apps.", "Write an address or a search.", "Secure sites need the console's date to be right." } },
				{ "pt-BR", { "Ligue e abra em Apps.", "Escreva um endereço ou uma pesquisa.", "Sites seguros precisam da data certa no console." } } };
		return made;
	};
	const std::vector<Plugin> catalog = {
		plugin("browser", "0.1.0", "Browser", "Navegador", "Opens simple websites.", "Abre sites simples.", 6'000'000),
		plugin("controllers", "0.1.0", "More controllers", "Mais controles", "Generic USB, PlayStation and Xbox One controllers.",
			"Controles USB genéricos, de PlayStation e de Xbox One.", 90'000),
		plugin("emulators", "0.2.0", "Emulators", "Emuladores", "NES, Game Boy and others, with your games in the Games tab.",
			"NES, Game Boy e outros, com seus jogos na aba Jogos.", 4'000'000),
	};
	std::vector<Plugin> installed, available;
	PluginStatus plugin_status;
	plugin_status.state = PluginStatus::Idle;
	std::vector<FreeGame> free_games;
	std::vector<GameServer> servers;
	std::shared_ptr<const Shelf> shelf = make_shelf({});
	std::vector<Download> downloads;
	// With a server that doesn't answer and a download that lost the network, or with all well, as the READMEs and the site show them.
	const auto make_downloads = [&](bool well) {
		const auto game = [](const char *id, const char *name, const char *system, uint64_t bytes, uint32_t cover) {
			const char *const folder = std::string_view(system) == "Xbox 360" ? "Games/" : "Roms/";
			return ServerGame{ .id = id, .name = name, .system = system, .bytes = bytes, .files = "x.json", .path = std::string(folder) + name, .title_id = cover * 7919 };
		};
		const auto index = std::make_shared<ServerIndex>(ServerIndex{ english ? "My shelf" : "Minha estante",
						{ game("a", "Glacier", "Xbox 360", 6'812'000'000, 9), game("b", "Solaris 4", "Xbox 360", 7'104'000'000, 5),
							game("c", "He Run", "PS1", 41'000'000, 11), game("d", "Nova", "NES", 40'976, 10), game("e", "Miniplanets", "Mega Drive", 524'288, 12) } });
		index->streaming = true;
		servers = { { "http://192.168.0.5:8360/", GameServer::Ready, index } };
		if (!well)
			servers.push_back({ "http://me:secret@192.168.0.9/", GameServer::Unreachable });
		shelf = make_shelf({ { index, servers[0].url } });
		downloads = { { servers[0].url, index->games[0], Download::Running, Download::None, 2'900'000'000, 6'812'000'000, 9'400'000, 0 },
			{ servers[0].url, index->games[1], well ? Download::Waiting : Download::Retrying, well ? Download::None : Download::Network, 410'000'000, 7'104'000'000, 0, well ? 0 : 8 },
			{ servers[0].url, index->games[3], Download::Done, Download::None, 40'976, 40'976, 0, 0 } };
	};
	ControllersLink *driven = nullptr;
	DriveHealth drive_health = { .model = "ST9320325AS", .hours = 24142, .degrees = 44 };
	std::vector<Game> library;
	std::vector<ThemeFile> more_themes;
	const auto shot = [&](const char *name, size_t games, size_t apps, std::initializer_list<uint16_t> presses, int width, Theme theme = {}, Settings settings = {}) {
		if (wanted_names != argv + argc && std::none_of(wanted_names, argv + argc, [&](const char *wanted) { return std::string_view(wanted) == name; }))
			return;
		Interface interface(theme, languages(), english ? "en" : "pt-BR", settings);
		interface.set_drives(drives);
		(void)interface.set_drive_health(drive_health);
		if (settings.save_backup) {
			const auto saved = std::make_shared<SavedGames>();
			for (uint32_t i = 0; i < 14; i++)
				(*saved)[i * 7919] = { { "20270102-003800", "", { { "SAVE", 3'648'000, "" } } }, { "20270101-221500", "", { { "SAVE", 3'640'000, "" } }, "", "usb0:/" }, { "20261224-190300", "", { { "SAVE", 3'120'000, "" } } } };
			interface.set_saves(true, { .state = SaveBackupStatus::Copied, .games = saved });
		}
		interface.set_achievements({ { 0, { 12, 50 } }, { 7919, { 50, 50 } }, { 2 * 7919, { 0, 43 } }, { 8 * 7919, { 104, 120 } } });
		interface.set_library(library.empty() ? make_library(games, apps) : library);
		interface.set_update(shown_update);
		interface.set_plugins(installed, available);
		interface.set_free_games(free_games);
		interface.set_plugin_status(plugin_status);
		interface.set_servers(servers, shelf);
		interface.set_downloads(downloads);
		interface.set_controllers(driven);
		interface.set_themes(more_themes);
		if (std::string_view(name).starts_with("release")) {
			interface.set_release_notes(std::make_shared<const std::string>(load_file("docs/releases/0.0.4-beta.md", 16384)));
			interface.show_news_of("0.0.4");
		}
		Picture picture{ width, width * 9 / 16 };
		// Some time of it, for its graph.
		if (std::string_view(name).starts_with("system")) {
			// Some minutes of a game that warmed it up.
			Status before = status;
			for (int i = 0; i < 90; i++) {
				const bool still = std::string_view(name) == "system-still"; // as a console that no one plays on is
				const float warm = 8 * (still ? 1 : std::min(1.0f, static_cast<float>(i) / 50)), wave = (still ? 0.3f : 1) * (std::sin(static_cast<float>(i) * 0.5f) + std::sin(static_cast<float>(i) * 0.17f));
				before.heat = Heat{ 50 + warm + wave, 47.5f + warm + 0.7f * wave, 45 + warm / 2 + 0.3f * wave };
				frame(interface, before, picture, 2, false);
			}
		}
		if (std::string_view(name).starts_with("transfers") && !downloads.empty()) {
			std::vector<Download> now = downloads;
			for (int i = 0; i < 130; i++) {
				const float wave = 1 + 0.35f * std::sin(static_cast<float>(i) * 0.31f) + 0.2f * std::sin(static_cast<float>(i) * 1.7f);
				now[0].speed = i > 60 && i < 66 ? 0 : static_cast<uint32_t>(8'000'000 * wave);
				now[0].done = downloads[0].done - static_cast<uint64_t>(130 - i) * 1'000'000;
				interface.set_downloads(now);
				frame(interface, status, picture, 1, false);
			}
			interface.set_downloads(downloads);
		}
		// Something always comes, or the graph would fall.
		std::vector<Download> moving = downloads;
		const auto come = [&] {
			if (std::string_view(name).starts_with("transfers")) {
				moving[0].done += 1000;
				interface.set_downloads(moving);
			}
		};
		for (const uint16_t press : presses) {
			come();
			answer(interface, interface.update(press));
			frame(interface, status, picture, 0.5f, false);
		}
		// Until a screen that's coming in has come.
		for (int i = 0; i < 12; i++) {
			come();
			frame(interface, status, picture, 0.05f, false);
		}
		come();
		const unsigned long before = allocations_so_far();
		frame(interface, status, picture, 0.5f, !folder.empty());
		costs.add(name, cost_of(*ImGui::GetDrawData(), allocations_so_far() - before));
		if (!folder.empty())
			save(picture, folder + "/" + name + ".tga");
	};
	shot("home", 14, 3, {}, 1280);
	shot("home-few", 1, 0, { BUTTON_DOWN }, 1280);
	shot("home-two", 1, 1, {}, 1280);
	shot("home-cards", 14, 8, { BUTTON_DOWN }, 1280);
	shot("home-apps", 14, 8, { BUTTON_DOWN, BUTTON_RIGHT }, 1280);
	shot("home-none", 0, 0, {}, 1280);
	shot("games", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_RIGHT, BUTTON_RIGHT }, 1920, {}, { .layout = Layout::Covers });
	shot("games-platforms", 24, 3, { BUTTON_RIGHT_SHOULDER }, 1280, {}, { .layout = Layout::Covers, .by_platform = true });
	shot("list-platforms", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN }, 1280, {}, { .layout = Layout::List, .by_platform = true });
	shot("showcase-platforms", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_RIGHT }, 1280, {}, { .layout = Layout::Showcase, .by_platform = true });
	shot("games-end", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN }, 1280, {}, { .layout = Layout::Covers });
	Theme theme;
	theme.accent = 0xFF9A4D;
	theme.background_top = 0x1A2A3E;
	theme.background_bottom = 0x0F1722;
	theme.surface = 0x1E2A3A;
	theme.corner_radius = 0;
	shot("theme", 14, 3, {}, 1280, theme);
	// The colors Settings offers, for the site's own picker: look-<accent>-<background>, with the free games whose covers
	// (ucity.png, ucity-wide.jpg and so on) are in the folder that ART names. tools/looks.sh asks for them.
	if (const char *const art_folder = getenv("ART"); art_folder && !folder.empty()) {
		const uint32_t ACCENTS[] = { 0x4CCB6C, 0x5AA9FF, 0xFF9A4D, 0xFF86B0, 0xF2CF4A, 0xF3F5F4 };
		const uint32_t GROUNDS[][3] = { { 0x151918, 0x151918, 0x222827 }, { 0x1A2A3F, 0x0C121B, 0x1C2736 },
			{ 0x352139, 0x150F18, 0x2B2030 }, { 0x1B3A2B, 0x0C130F, 0x1B2822 } };
		const Status usual = status;
		const std::vector<Drive> usual_drives = std::exchange(drives, { { Drive::HardDrive, 0, "hdd:/", 320'000'000'000, 314'000'000'000 } });
		for (const auto &[id, name] : { std::pair("ucity", "uCity"), std::pair("herun", "He Run"), std::pair("miniplanets", "Miniplanets"),
				 std::pair("thwaite", "Thwaite"), std::pair("speed", "Speed Test"), std::pair("240p", "240p Test"), std::pair("browser", "Browser") }) {
			Game game;
			game.name = name;
			const bool app = name == std::string_view("Browser");
			game.path = std::string(app ? "hdd:/Emulators/" : "hdd:/Roms/") + id;
			game.kind = app ? GameKind::Folder : GameKind::Rom;
			game.last_played = app ? 0 : status.now - static_cast<int64_t>(library.size() + 1) * 4000;
			library.push_back(game);
		}
		status.disc = DiscDrive::Empty;
		status.memory_used = 64u << 20;
		status.art = [&](const Game &game, Art art) {
			return picture_in(art_folder + game.path.substr(game.path.rfind('/')) + (art == Art::Wide ? "-wide.jpg" : ".png"), art);
		};
		for (size_t i = 0; i < std::size(ACCENTS); i++) {
			for (size_t j = 0; j < std::size(GROUNDS); j++) {
				Theme look;
				look.accent = ACCENTS[i];
				look.background_top = GROUNDS[j][0];
				look.background_bottom = GROUNDS[j][1];
				look.surface = GROUNDS[j][2];
				shot(("look-" + std::to_string(i) + "-" + std::to_string(j)).c_str(), 0, 0, {}, 1920, look);
			}
		}
		// For the READMEs, as it needs a second drive.
		drives.push_back({ Drive::Usb, 1, "usb0:/", 128'000'000, 41'000'000 });
		library[1].size_bytes = 1'281'908;
		shot("look-move", 14, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_RIGHT, BUTTON_Y, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_A }, 1920, {}, { .layout = Layout::Covers });
		library.clear();
		status = usual;
		drives = usual_drives;
	}
	shot("panel", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_START, BUTTON_DOWN, BUTTON_DOWN, BUTTON_RIGHT_SHOULDER }, 1280);
	shot("details", 14, 3, { BUTTON_RIGHT, BUTTON_Y }, 1280);
	shot("details-saves", 14, 3, { BUTTON_RIGHT, BUTTON_Y, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN }, 1280, {}, { .save_backup = true });
	shot("move", 14, 3, { BUTTON_RIGHT, BUTTON_Y, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_A }, 1280);
	shot("saves", 14, 3, { BUTTON_RIGHT, BUTTON_Y, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_A }, 1280, {}, { .save_backup = true });
	shot("saves-restore", 14, 3, { BUTTON_RIGHT, BUTTON_Y, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_A, BUTTON_A }, 1280, {}, { .save_backup = true });
	shot("small", 40, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_DOWN }, 1280, {}, { .size = CoverSize::Small });
	shot("mosaic", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_RIGHT, BUTTON_DOWN }, 1280, {}, { .layout = Layout::Mosaic });
	shot("showcase", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_RIGHT }, 1280, {}, { .layout = Layout::Showcase });
	shot("list", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_DOWN }, 1280, {}, { .layout = Layout::List, .sort = SortOrder::LastPlayed });
	status.holding_b = 0.7f;
	shot("closing", 14, 3, { BUTTON_BACK }, 1280);
	status.holding_b = 0;
	status.avatar = drawn_cover(2);
	shot("menu-avatar", 14, 3, { BUTTON_BACK }, 1280);
	status.avatar.reset();
	const std::string profile = std::exchange(status.profile, "");
	shot("menu-no-profile", 14, 3, { BUTTON_BACK }, 1280);
	status.profile = profile;
	status.disc = DiscDrive::Empty;
	shot("disc-empty", 14, 3, { BUTTON_BACK }, 1280);
	status.disc = DiscDrive::Open;
	shot("disc-open", 14, 3, { BUTTON_BACK }, 1280);
	status.disc = DiscDrive::Disc;
	shot("apps-none", 3, 0, { BUTTON_RIGHT_SHOULDER, BUTTON_RIGHT_SHOULDER }, 1280);

	constexpr uint16_t RB = BUTTON_RIGHT_SHOULDER, LB = BUTTON_LEFT_SHOULDER, DOWN = BUTTON_DOWN, RIGHT = BUTTON_RIGHT, A = BUTTON_A;
	shot("apps", 14, 5, { RB, RB, RIGHT }, 1280);
	shot("names-hidden", 14, 5, { RB, RIGHT }, 1280, {}, { .layout = Layout::Covers, .show_names = false });
	shot("menu", 14, 5, { BUTTON_BACK, DOWN }, 1280);
	shot("delete", 14, 5, { RB, BUTTON_Y, DOWN, DOWN, DOWN, A }, 1280);
	{
		// One that installed something too, and with the longest name.
		const std::filesystem::path content = "hdd:/Content/0000000000000000";
		for (uint32_t i = 1; i < 14; i++) {
			char title[9];
			snprintf(title, sizeof title, "%08X", static_cast<unsigned>(i * 7919));
			std::filesystem::create_directories(content / title / "00000002");
		}
		shot("delete-all", 14, 5, { RB, RIGHT, BUTTON_Y, DOWN, DOWN, DOWN, A }, 1280);
		std::filesystem::remove_all("hdd:");
	}
	shot("files", 14, 3, { RB, RB, RB, DOWN, DOWN, RIGHT, DOWN }, 1280);
	drives.push_back({ Drive::Usb, 2, "usb1:/", 0, 0, true });
	shot("files-unreadable", 14, 3, { RB, RB, RB, DOWN, DOWN, DOWN }, 1280);
	drives.pop_back();
	shot("files-hdd", 14, 3, { RB, RB, RB, DOWN, RIGHT }, 1280);
	shot("folders", 14, 3, { RB, RB, RB, DOWN, A, RIGHT, A, DOWN }, 1280, {}, { .files_by_folder = true });
	shot("file-actions", 14, 3, { RB, RB, RB, DOWN, DOWN, A, DOWN, BUTTON_Y }, 1280, {}, { .files_by_folder = true });
	shot("rename", 14, 3, { RB, RB, RB, DOWN, DOWN, A, DOWN, BUTTON_Y, DOWN, DOWN, A, A }, 1280, {}, { .files_by_folder = true });
	shot("controllers", 14, 3, { LB, LB }, 1280);
	shot("pad-test", 14, 3, { LB, LB, A, RB, DOWN, BUTTON_LEFT }, 1280);
	// A PlayStation 4 controller, as the plug-in's driver shows it.
	const auto link = std::make_unique<ControllersLink>();
	link->pads[0].kind = 1;
	link->pads[0].model = 0x054C09CC;
	driven = link.get();
	status.pads = { { .name = std::string(pad_name(0x054C09CC)), .place = 0 } };
	shot("pad-sheet", 14, 3, { LB, LB, BUTTON_Y }, 1280);
	shot("pad-map", 14, 3, { LB, LB, BUTTON_Y, A }, 1280);
	shot("pad-map-stick", 14, 3, { LB, LB, BUTTON_Y, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A }, 1280);
	driven = nullptr;
	status.pads = { { .name = "Xbox 360", .buttons = BUTTON_A, .left_x = 20000 } };
	shot("look", 14, 3, { LB, LB, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280);
	shot("look-own", 14, 3, { LB, LB, DOWN, A, DOWN, DOWN, DOWN, RIGHT, A }, 1280);
	shot("look-shown", 14, 3, { LB, LB, DOWN, A, DOWN, DOWN, DOWN, RIGHT, RIGHT, A, RIGHT, RIGHT, RIGHT }, 1280);
	shot("look-straight", 30, 3, { LB, LB, DOWN, A, DOWN, DOWN, DOWN, RIGHT, RIGHT, RIGHT }, 1280, { .corner_radius = 0 });
	status.author = drawn_cover(2);
	shot("credits", 14, 3, { LB, LB, BUTTON_UP, BUTTON_UP }, 1920);
	status.author.reset();
	shot("release", 14, 3, { 0, 0 }, 1280);
	shot("release-all", 14, 3, { 0, 0, RIGHT, A }, 1280);
	shot("release-waits", 14, 3, { 0, 0, A, RB }, 1280);
	shot("news", 14, 3, { LB, LB, BUTTON_UP }, 1280);
	shot("general-straight", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN }, 1280, { .corner_radius = 0 });
	shot("games-straight", 30, 3, { RB, RIGHT, RIGHT }, 1280, { .corner_radius = 0 }, { .layout = Layout::Covers });
	shot("picker", 14, 3, { LB, LB, DOWN, A, DOWN, DOWN, DOWN, RIGHT, RIGHT, RIGHT, RIGHT, RIGHT, RIGHT, A, RB, RB, RB, RB, RB, RB, RB, RB }, 1280);
	shot("picker-ground", 14, 3, { LB, LB, DOWN, A, BUTTON_UP, RIGHT, RIGHT, RIGHT, RIGHT, A }, 1280);
	shot("themes", 14, 3, { LB, LB, DOWN, A }, 1280);
	shot("themes-shown", 14, 3, { LB, LB, DOWN, A, RIGHT, RIGHT }, 1280);
	{
		std::vector<ThemeFile> users;
		for (const auto &[name, accent] : std::initializer_list<std::pair<const char *, uint32_t>>{ { "Neon", 0x00E5FF }, { "Forest", 0x9CCC65 }, { "Coral", 0xFF7F6B }, { "Gold", 0xF2CF4A }, { "Berry", 0xD16BFF }, { "Mint", 0x7FE0C0 } }) {
			Theme theme = { .name = name, .accent = accent };
			set_background(theme, accent);
			users.push_back({ theme, name });
		}
		more_themes = std::move(users);
		shot("themes-full", 14, 3, { LB, LB, DOWN, A, DOWN, DOWN, DOWN }, 1280);
		more_themes.clear();
	}
	shot("language", 14, 3, { LB, LB, DOWN, DOWN, DOWN, A, BUTTON_UP, A }, 1280);
	shot("access", 14, 3, { LB, LB, DOWN, DOWN, A, DOWN }, 1280, {}, { .less_motion = true });
	shot("safe-system", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280, {}, { .safe_colors = true });
	shot("safe-home", 14, 3, {}, 1280, {}, { .safe_colors = true });
	shot("safe-look", 14, 3, { LB, LB, DOWN, A }, 1280, {}, { .safe_colors = true });
	shot("access-safe", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN }, 1280, {}, { .fan = 90, .safe_colors = true });
	{
		const Settings all = { .large_text = true, .high_contrast = true, .less_motion = true, .safe_colors = true };
		shot("large-home", 14, 3, {}, 1280, {}, all);
		shot("large-games", 24, 3, { RB, RIGHT }, 1280, {}, all);
		shot("large-list", 24, 3, { RB, DOWN }, 1280, {}, { .layout = Layout::List, .large_text = true });
		shot("large-details", 14, 3, { RB, BUTTON_Y }, 1280, {}, { .large_text = true });
		shot("large-options", 14, 3, { RB, BUTTON_START }, 1280, {}, { .large_text = true });
		shot("large-files", 14, 3, { RB, RB, RB, A }, 1280, {}, { .large_text = true });
		shot("large-controllers", 14, 3, { LB, LB }, 1280, {}, { .large_text = true });
		shot("large-look", 14, 3, { LB, LB, DOWN, A, DOWN, DOWN, DOWN, DOWN }, 1280, {}, all);
		shot("large-access", 14, 3, { LB, LB, DOWN, DOWN, A }, 1280, {}, all);
		shot("large-general", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A }, 1280, {}, { .fan = 70, .large_text = true });
		shot("large-network", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A }, 1280, {}, { .ftp = true, .large_text = true });
		shot("large-system", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280, {}, { .large_text = true });
		shot("large-menu", 14, 3, { BUTTON_BACK }, 1280, {}, { .large_text = true });
		shot("large-search", 14, 3, { LB }, 1280, {}, { .large_text = true });
	}
	shot("spanish-home", 14, 3, {}, 1280, {}, { .language = "es" });
	shot("spanish-general", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A }, 1280, {}, { .language = "es" });
	shot("spanish-system", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280, {}, { .language = "es" });
	shot("spanish-controllers", 14, 3, { LB, LB }, 1280, {}, { .language = "es" });
	shot("kids", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, A, DOWN, RIGHT, RIGHT, DOWN }, 1280);
	shot("kids-pin", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, A, RIGHT, A, A, RIGHT, A }, 1280);
	shot("kids-home", 14, 3, {}, 1280, {}, { .kids = true, .kids_pin = lock_pin("1234") });
	shot("kids-games", 14, 3, { RB }, 1280, {}, { .kids = true, .kids_pin = lock_pin("1234") });
	shot("kids-menu", 14, 3, { BUTTON_BACK }, 1280, {}, { .kids = true, .kids_pin = lock_pin("1234") });
	shot("languages", 14, 3, { LB, LB, DOWN, DOWN, DOWN, A }, 1280);
	shot("general", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN }, 1280);
	shot("covers-address", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280, {}, { .covers = { "http://192.168.0.5:8360/Covers/" } });
	const Settings two_covers = { .covers = { "http://192.168.0.5:8360/Covers/", "https://example.com/art/{system}/{name}.png" } };
	shot("covers-many", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280, {}, two_covers);
	shot("covers-list", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A }, 1280, {}, two_covers);
	shot("covers-edit", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A, DOWN, A, A }, 1280, {}, two_covers);
	shot("time-zone", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A }, 1280, {}, { .time_zone = -180 });
	shot("network", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A }, 1280, {}, { .ftp = true });
	shot("network-off", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A }, 1280);
	shot("network-saves", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A, BUTTON_UP }, 1280, {}, { .ftp = true, .save_backup = true });
	shot("assistants", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN }, 1280, {}, { .ftp = true, .assistants = true });
	shot("system", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280);
	{
		const std::vector<Drive> usual = std::exchange(drives, { { Drive::HardDrive, 0, "hdd:/", 314'000'000'000, 293'000'000'000 } });
		shot("system-still", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280, { .accent = 0x15A6F0, .background_top = 0x20303E, .background_bottom = 0x0F151B, .surface = 0x28313A, .corner_radius = 8 });
		drives = usual;
	}
	shot("fan", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN, RIGHT }, 1280, {}, { .fan = 70 });
	shot("fan-blue", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280, { .accent = 0x15A6F0, .background_top = 0x20303E, .background_bottom = 0x0F151B, .surface = 0x28313A, .corner_radius = 8 }, { .fan = 70 });
	shot("fan-most", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A }, 1280, {}, { .fan = 100 });
	status.bad_memory = true;
	shot("system-bad", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280);
	status.bad_memory = false;
	{
		const DriveHealth good = std::exchange(drive_health, { DriveHealth::Failing, "ST9320325AS", 2031, 40, 24142, 51 });
		shot("system-failing", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280);
		drive_health.state = DriveHealth::Worn, drive_health.moved_sectors = 12, drive_health.unreadable_sectors = 0;
		shot("system-worn", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN }, 1280, {}, { .bad_sectors = 12 });
		drive_health = good;
	}
	const auto shot_update = [&](const char *name, UpdateStatus update, std::initializer_list<uint16_t> presses) {
		shown_update = update;
		shot(name, 14, 3, presses, 1280);
		shown_update = {};
	};
	shot_update("update", { UpdateStatus::Available, UpdateStatus::None, "0.0.5", 0 }, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A });
	shot_update("update-ready", { UpdateStatus::Available, UpdateStatus::None, "0.0.5", 0 }, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN });
	shot_update("update-on", { UpdateStatus::Downloading, UpdateStatus::None, "0.0.5", 42 }, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN });
	shot_update("update-refused", { UpdateStatus::Failed, UpdateStatus::Untrusted, "", 0 }, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN });
	Settings settings_with_servers;
	shot("plugins-none", 14, 3, { LB, LB, LB }, 1280);
	available = installed = catalog;
	installed.erase(installed.begin());
	installed[1].version = "0.1.0";
	shot("plugins", 14, 3, { LB, LB, LB, DOWN }, 1280);
	shot("plugin-install", 14, 3, { LB, LB, LB, DOWN, DOWN, DOWN, A }, 1280);
	shot("plugin-details", 14, 3, { LB, LB, LB, DOWN, BUTTON_Y }, 1280);
	{
		const std::string listed = load_file(std::string(TESTS_FOLDER) + "/../plugins/games.json", 1 << 20);
		free_games = parse_catalog(R"({"app":"xtreme360-plugins","number":1,"games":)" + listed + "}")->games;
		free_games[1].here = true;
		status.free_games = free_banner();
		shot("plugins-games-down", 14, 3, { LB, LB, LB, DOWN, DOWN }, 1280);
		shot("plugins-games", 14, 3, { LB, LB, LB }, 1280);
		shot("free-games", 14, 3, { LB, LB, LB, A, DOWN, DOWN }, 1280);
		shot("free-games-last", 14, 3, { LB, LB, LB, A, BUTTON_UP }, 1280);
		plugin_status = { PluginStatus::Installing, "games/ucity", 42 };
		shot("free-games-coming", 14, 3, { LB, LB, LB, A, BUTTON_UP }, 1280);
		plugin_status = {};
		plugin_status.state = PluginStatus::Idle;
		free_games.clear();
	}
	const std::vector<Plugin> two = std::exchange(installed, catalog);
	shot("apps-plugin", 14, 3, { RB, RB }, 1280, {}, { .plugins_on = { "browser", "emulators" } });
	shot("apps-plugin-details", 14, 0, { RB, RB, BUTTON_Y }, 1280, {}, { .plugins_on = { "browser" } });
	shot("plugin-turned-on", 14, 3, { LB, LB, LB, A, A }, 1280);
	installed = two;
	plugin_status = { PluginStatus::Installing, "browser", 42 };
	shot("plugin-coming", 14, 3, { LB, LB, LB, DOWN, DOWN, DOWN }, 1280);
	plugin_status = {};
	plugin_status.state = PluginStatus::Idle;
	make_downloads(true);
	settings_with_servers.layout = Layout::Covers;
	settings_with_servers.servers = { servers[0].url };
	shot("games-servers", 4, 3, { RB, RIGHT }, 1280, {}, settings_with_servers);
	shot("games-search", 4, 3, { RB, BUTTON_LEFT_THUMB, RIGHT, RIGHT, RIGHT, RIGHT, A }, 1280, {}, settings_with_servers);
	shot("transfers", 4, 3, { RB, BUTTON_RIGHT_THUMB }, 1280, {}, settings_with_servers);
	{
		const auto coming = std::exchange(downloads, {});
		shot("games-offer-there", 4, 3, { RB, BUTTON_LEFT, BUTTON_LEFT, A }, 1280, {}, settings_with_servers);
		downloads = coming;
	}
	make_downloads(false);
	settings_with_servers.servers = { servers[0].url, servers[1].url };
	shot("games-nothing", 4, 3, { RB, BUTTON_LEFT_THUMB, DOWN, DOWN, DOWN, DOWN, RIGHT, A, BUTTON_START }, 1280, {}, settings_with_servers);
	shot("games-bar", 4, 3, { RB, BUTTON_UP }, 1280, {}, settings_with_servers);
	shot("games-offer", 4, 3, { RB, RIGHT, RIGHT, RIGHT, BUTTON_Y }, 1280, {}, settings_with_servers);
	shot("games-coming", 4, 3, { RB, BUTTON_LEFT, BUTTON_LEFT, A }, 1280, {}, settings_with_servers);
	shot("transfers-off", 4, 3, { RB, BUTTON_RIGHT_THUMB, BUTTON_UP, A }, 1280, {}, settings_with_servers);
	shot("transfers-hold", 4, 3, { A }, 1280, {}, settings_with_servers);
	shot("transfers-cancel", 4, 3, { RB, BUTTON_RIGHT_THUMB, DOWN, BUTTON_X }, 1280, {}, settings_with_servers);
	shot("games-servers-options", 4, 3, { RB, BUTTON_START }, 1280, {}, settings_with_servers);
	Settings others = settings_with_servers;
	others.layout = Layout::List;
	shot("list-servers", 4, 3, { RB, RIGHT, RIGHT }, 1280, {}, others);
	others.layout = Layout::Mosaic;
	shot("mosaic-servers", 4, 3, { RB, RIGHT, RIGHT }, 1280, {}, others);
	others.layout = Layout::Showcase;
	shot("showcase-servers", 4, 3, { RB, RIGHT, RIGHT, RIGHT }, 1280, {}, others);
	others.layout = Layout::Covers;
	others.by_platform = true;
	shot("servers-platforms", 4, 3, { RB }, 1280, {}, others);
	shot("server-one", 4, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, BUTTON_UP }, 1280, {}, { .servers = { servers[0].url } });
	shot("server-address", 4, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, BUTTON_UP, A }, 1280);
	{
		Settings hidden = settings_with_servers;
		hidden.hide_private = hidden.ftp = true;
		shot("hidden-general", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN }, 1280, {}, hidden);
		shot("hidden-network", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A }, 1280, {}, hidden);
		shot("hidden-menu", 14, 3, { BUTTON_BACK }, 1280, {}, hidden);
		shot("hidden-servers", 4, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, BUTTON_UP, A, DOWN }, 1280, {}, hidden);
	}
	shot("servers-list", 4, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, BUTTON_UP, A, DOWN }, 1280, {}, settings_with_servers);
	// As many as a server may have.
	{
		const auto before = std::exchange(shelf, nullptr);
		auto many = std::make_shared<ServerIndex>();
		for (int i = 0; i < 10000; i++)
			many->games.push_back({ .id = "g" + std::to_string(i), .name = "Game " + std::to_string(i * 7919 % 10007), .system = i % 3 ? "Xbox 360" : "PS1", .bytes = 1'000'000u * static_cast<uint64_t>(i % 977), .files = "x.json" });
		shelf = make_shelf({ { many, servers[0].url } });
		shot("games-thousands", 4, 3, { RB, BUTTON_LEFT }, 1280, {}, settings_with_servers);
		shelf = before;
	}
	shot("downloads-address", 14, 3, { LB, LB, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A, DOWN, DOWN, DOWN, DOWN, A, BUTTON_Y, BUTTON_Y, A }, 1280, {}, settings_with_servers);
	servers.clear();
	shelf = make_shelf({});
	downloads.clear();
	covers = false;
	shot("home-bare", 14, 3, {}, 1280);
	shot("games-bare", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_RIGHT }, 1280, {}, { .layout = Layout::Covers });
	shot("mosaic-bare", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_RIGHT }, 1280, {}, { .layout = Layout::Mosaic });
	shot("showcase-bare", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_RIGHT }, 1280, {}, { .layout = Layout::Showcase });
	shot("list-bare", 24, 3, { BUTTON_RIGHT_SHOULDER, BUTTON_DOWN }, 1280, {}, { .layout = Layout::List });
	covers = true;
	shot("search", 14, 3, { LB }, 1280);
	shot("search-typed", 14, 3, { LB, DOWN, DOWN, DOWN, A, BUTTON_UP, RIGHT, RIGHT, A }, 1920);

	// What moves, a frame out of two after a press: asked for by its name only.
	const auto moving = [&](const std::string &name, std::initializer_list<uint16_t> presses, uint16_t last, Settings settings) {
		Interface interface({}, languages(), english ? "en" : "pt-BR", settings);
		interface.set_library(make_library(24, 3));
		Picture picture{ 1280, 720 };
		for (const uint16_t press : presses) {
			(void)interface.update(press);
			for (int i = 0; i < 20; i++)
				frame(interface, status, picture, 0.05f, false);
		}
		(void)interface.update(last);
		for (int i = 0; i < 12; i++) {
			frame(interface, status, picture, 1 / 60.0f, i % 2);
			if (i % 2)
				save(picture, folder + "/" + name + "-" + std::to_string(i) + ".tga");
		}
	};
	if (!folder.empty() && std::any_of(wanted_names, argv + argc, [](const char *name) { return std::string_view(name) == "moving"; })) {
		moving("moving-switches", { LB, LB, DOWN, DOWN, DOWN, DOWN, A }, A, { .auto_update = true });
		moving("moving-games", { RB, RIGHT }, RIGHT, {});
		moving("moving-home", { RIGHT, BUTTON_LEFT }, RIGHT, {});
	}

	if (!folder.empty())
		return failures ? 1 : 0;

	// In every layout each game has a place of its own, all can be reached from the first, and the way back is there too.
	for (int layout = 0; layout < 4; layout++) {
		for (int size = 0; size < 3; size++) {
			for (const size_t count : { 0, 1, 2, 6, 7, 23, 60 }) {
				const Placement placement = place_games(static_cast<Layout>(layout), static_cast<CoverSize>(size), count);
				CHECK(placement.boxes.size() == count);
				std::vector<size_t> reached = count ? std::vector<size_t>{ 0 } : std::vector<size_t>{};
				for (size_t i = 0; i < reached.size(); i++) {
					const Box &box = placement.boxes[reached[i]];
					const float scroll = placement.scroll(reached[i]);
					const float near = (placement.sideways ? box.x : box.y) - scroll, far = near + (placement.sideways ? box.w : box.h);
					CHECK(near > -0.1f && far < (placement.sideways ? placement.view.w : placement.view.h) + 0.6f);
					for (const uint16_t direction : { BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT }) {
						const size_t next = placement.step(reached[i], direction);
						if (std::find(reached.begin(), reached.end(), next) == reached.end())
							reached.push_back(next);
					}
				}
				CHECK(reached.size() == count);
				// Going on to the right never stops, and where all are alike it passes by each one and is back at the first.
				if (size_t at = 0; count) {
					std::vector<size_t> passed(count);
					for (size_t i = 0; i < count; i++) {
						const size_t next = placement.step(at, BUTTON_RIGHT);
						CHECK(count == 1 || next != at);
						CHECK(layout == static_cast<int>(Layout::Mosaic) || placement.step(next, BUTTON_LEFT) == at);
						passed[at = next]++;
					}
					CHECK(layout == static_cast<int>(Layout::Mosaic) || (at == 0 && std::count(passed.begin(), passed.end(), 1u) == static_cast<std::ptrdiff_t>(count)));
				}
				if (layout == static_cast<int>(Layout::List) && count) {
					CHECK(placement.step(0, BUTTON_UP) == count - 1 && placement.step(count - 1, BUTTON_DOWN) == 0);
				}
				for (size_t i = 0; i < count; i++) {
					for (size_t j = 0; j < i; j++) {
						const Box &a = placement.boxes[i], &b = placement.boxes[j];
						CHECK(a.x + a.w <= b.x + 0.1f || b.x + b.w <= a.x + 0.1f || a.y + a.h <= b.y + 0.1f || b.y + b.h <= a.y + 0.1f);
					}
				}
			}
		}
	}

	// In Look, going along shows each choice; A confirms it and goes on to the first of the next line, never as far as
	// undoing it all. What isn't confirmed goes as its line is left.
	{
		Interface look({}, languages(), "en", {});
		const auto press = [&](std::initializer_list<uint16_t> presses) {
			bool saved = false;
			for (const uint16_t one : presses)
				saved |= look.update(one).save_theme;
			return saved;
		};
		CHECK(!press({ LB, LB, DOWN, A, DOWN, DOWN, DOWN, RIGHT, RIGHT }) && look.theme().accent == 0xFF9A4D);
		CHECK(!press({ DOWN }) && look.theme() == Theme{} && !press({ BUTTON_UP, RIGHT, LB }) && look.theme() == Theme{});
		CHECK(!press({ RB, A, RIGHT }) && look.theme().accent == 0x5AA9FF);
		CHECK(press({ A }) && look.theme().accent == 0x5AA9FF);
		CHECK(press({ A }) && look.theme().corner_radius == 0);
		press({ A, A, A, A, A, A, A });
		CHECK(look.theme().accent == 0x5AA9FF && look.theme().corner_radius == 0 && look.theme().shadow == 0);
		// The themes come after the last line, and are left by either side.
		CHECK(press({ DOWN, A }) && look.theme() == Theme{});
		CHECK(!press({ BUTTON_UP, RIGHT }) && look.theme().background_top == 0x1A2A3F && !press({ DOWN, RIGHT }) && look.theme().name == "Zorin");
	}

	// Going along the themes nothing moves, whatever transition each has. Choosing a transition shows it.
	{
		Interface still({ .transition = 0 }, languages(), "en", {});
		Picture none{ 1280, 720 };
		const auto drawn = [&] {
			frame(still, status, none, 1 / 60.0f, false);
			std::vector<float> all;
			for (const ImDrawList *const list : ImGui::GetDrawData()->CmdLists) {
				for (const ImDrawVert &vertex : list->VtxBuffer)
					all.insert(all.end(), { vertex.pos.x, vertex.pos.y, static_cast<float>(vertex.col >> IM_COL32_A_SHIFT) });
			}
			return all;
		};
		const auto moves = [&](uint16_t press) {
			(void)still.update(press);
			const std::vector<float> first = drawn();
			for (int i = 0; i < 90; i++)
				(void)drawn();
			return first != drawn();
		};
		(void)drawn();
		for (const uint16_t one : { LB, LB, DOWN, A })
			(void)moves(one);
		for (const uint16_t one : std::initializer_list<uint16_t>{ RIGHT, RIGHT, RIGHT, RIGHT, RIGHT, BUTTON_LEFT, BUTTON_LEFT, BUTTON_UP, BUTTON_LEFT })
			CHECK(!moves(one));
		for (const uint16_t one : { A, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN })
			(void)moves(one);
		CHECK(moves(RIGHT));
	}

	// The author's picture is asked for once each time that section is gone to, and never before.
	{
		Interface about({}, languages(), "en", {});
		const auto asks = [&](std::initializer_list<uint16_t> presses) {
			int times = 0;
			for (const uint16_t one : presses)
				times += about.update(one).author_picture;
			return times;
		};
		CHECK(asks({ 0, LB, LB, 0, BUTTON_UP, 0 }) == 0 && asks({ BUTTON_UP, 0, 0, 0 }) == 1 && asks({ BUTTON_UP, 0, DOWN, 0, 0 }) == 1);
	}

	// Without looking for updates none installs by itself, and one that does has to be looked for.
	{
		Interface general({}, languages(), "en", { .auto_update = true });
		const auto now = [&](std::initializer_list<uint16_t> presses) {
			for (const uint16_t one : presses)
				(void)general.update(one);
			return std::pair(general.settings().check_updates, general.settings().auto_update);
		};
		CHECK(now({ LB, LB, DOWN, DOWN, DOWN, DOWN, A }) == std::pair(true, true));
		CHECK(now({ A }) == std::pair(false, false) && now({ A }) == std::pair(true, false));
		CHECK(now({ DOWN, A }) == std::pair(true, true) && now({ A }) == std::pair(true, false));
		CHECK(now({ BUTTON_UP, A, DOWN, A }) == std::pair(true, true));
	}

	// X marks the game chosen, which stays chosen wherever that takes it.
	{
		Interface marking({}, languages(), "en", { .sort = SortOrder::Name, .favorites_first = true });
		std::vector<Game> games(3);
		for (size_t i = 0; i < games.size(); i++) {
			games[i].path = "hdd:/Games/" + std::to_string(i);
			games[i].name = std::string(1, static_cast<char>('A' + i));
		}
		marking.set_library(games);
		CHECK(marking.update(BUTTON_X).favorite.empty());
		(void)marking.update(RB);
		(void)marking.update(BUTTON_LEFT);
		for (int i = 0; i < 2; i++) {
			CHECK(marking.update(BUTTON_X).favorite == games[2].path);
			games[2].favorite = !games[2].favorite;
			marking.set_library(games);
		}
	}

	// The focus goes a little past where it's going and stays there, at any speed, and is there at once in another place.
	for (const float rate : { 20.0f, 30.0f, 60.0f }) {
		Elastic ring;
		const Box from = { 100, 100, 200, 60 }, to = { 400, 170, 120, 60 };
		uint32_t at = 7;
		CHECK(ring.follow(from, 1, at, 1 / rate).x == 100);
		float past = 0, widest = 0;
		Box now;
		for (float time = 0; time < 0.7f; time += 1 / rate) {
			now = ring.follow(to, 1, ++at, 1 / rate);
			past = std::max(past, now.x + now.w - 520);
			widest = std::max(widest, now.w);
			CHECK(now.w > 0 && now.h > 0 && now.x > 60 && now.x + now.w < 600);
		}
		CHECK(past > 1 && past < 60 && widest > 200);
		CHECK(now.x == 400 && now.y == 170 && std::fabs(now.w - 120) < 0.01f && std::fabs(now.h - 60) < 0.01f);
		CHECK(ring.follow(from, 2, ++at, 1 / rate).x == 100 && ring.follow(to, 2, at + 5, 1 / rate).x == 400);
	}

	// The chosen card comes forward, a little past its place, and the others go back, at any speed and however many there were.
	for (const float rate : { 20.0f, 30.0f, 60.0f }) {
		Lift cards;
		uint32_t at = 7;
		cards.follow(0, 1, at, 1 / rate);
		CHECK(cards.of(0) == 1 && cards.of(1) == 0);
		for (size_t card = 1; card < 20; card++) {
			cards.follow(card, 1, ++at, 1 / rate);
			CHECK(cards.of(card) > 0 && cards.of(card) < 1);
		}
		float most = 0;
		for (float time = 0; time < 0.8f; time += 1 / rate) {
			cards.follow(0, 1, ++at, 1 / rate);
			most = std::max(most, cards.of(0));
			std::vector<size_t> drawn;
			cards.each(0, 20, [&](size_t card) { drawn.push_back(card); });
			CHECK(drawn.size() == 20 && drawn.back() == 0 && std::set<size_t>(drawn.begin(), drawn.end()).size() == 20);
		}
		CHECK(most > 1 && most < 1.2f && cards.of(0) == 1);
		for (size_t card = 1; card < 20; card++)
			CHECK(cards.of(card) == 0);
		cards.follow(5, 2, ++at, 1 / rate);
		CHECK(cards.of(5) == 1 && cards.of(0) == 0);
	}

	// Over the keys too, each way.
	for (const uint16_t direction : { BUTTON_LEFT, BUTTON_RIGHT }) {
		Keyboard keyboard;
		std::vector<size_t> passed(Keyboard::COUNT);
		for (size_t i = 0; i < Keyboard::COUNT; i++) {
			keyboard.step(direction);
			passed[keyboard.at]++;
		}
		CHECK(!keyboard.at && std::count(passed.begin(), passed.end(), 1u) == static_cast<std::ptrdiff_t>(Keyboard::COUNT));
	}
	Keyboard keyboard;
	keyboard.step(BUTTON_UP);
	CHECK(keyboard.at == Keyboard::SPACE);
	keyboard.step(BUTTON_DOWN);
	CHECK(keyboard.at < Keyboard::COLUMNS && move_along(0, 3, BUTTON_UP) == 2 && move_along(2, 3, BUTTON_DOWN) == 0 && move_along(5, 0, BUTTON_DOWN) == 0);

	// An assistant adds an address, puts one right, and never has the same twice.
	{
		Interface some({}, languages(), "en", { .covers = { "https://name:word@example.com/a/" } });
		const auto covers = [&](const char *address, const char *instead_of) {
			const bool saved = some.add_covers(address, instead_of).save_settings;
			std::string all = saved ? "" : "no ";
			for (const std::string &one : some.settings().covers)
				all += one + " ";
			return all;
		};
		CHECK(covers("example.com/{id}.png", "") == "https://name:word@example.com/a/ https://example.com/{id}.png ");
		CHECK(covers("https://example.com/b/", "https://example.com/c/").starts_with("no "));
		CHECK(covers("https://example.com/b/", shown_url("https://name:word@example.com/a/").c_str()) == "https://example.com/b/ https://example.com/{id}.png ");
		CHECK(covers("https://example.com/b/", "https://example.com/{id}.png") == "https://example.com/b/ " && covers("https://example.com/b/", "") == "https://example.com/b/ ");
	}

	// What opened something closes it too.
	{
		Interface some({}, languages(), "en", {});
		some.set_library(make_library(4, 0));
		make_downloads(false);
		some.set_servers(servers, shelf);
		some.set_downloads(downloads);
		for (const uint16_t button : { BUTTON_BACK, BUTTON_START, BUTTON_LEFT_THUMB, BUTTON_RIGHT_THUMB }) {
			(void)some.update(RB);
			(void)some.update(button);
			(void)some.update(button);
			(void)some.update(LB);
			CHECK(!some.b_closes()); // in Home, with nothing over it
		}
	}

	// RS opens the downloads, A stops the one chosen and X asks before it goes.
	{
		Interface some({}, languages(), "en", {});
		CHECK(some.update(BUTTON_RIGHT_THUMB).pause_download.empty() && !some.b_closes());
		make_downloads(false);
		some.set_servers(servers, shelf);
		some.set_downloads(downloads);
		(void)some.update(BUTTON_RIGHT_THUMB);
		CHECK(some.b_closes() && some.update(A).pause_download == downloads[0].game.id);
		(void)some.update(DOWN);
		CHECK(some.update(A).resume_download == downloads[1].game.id && some.update(BUTTON_X).remove_download.empty());
		(void)some.update(RIGHT);
		CHECK(some.update(A).remove_download == downloads[1].game.id);
		(void)some.update(BUTTON_B);
		CHECK(!some.b_closes());
	}

	// A on a text opens it with the plug-in for that, while it's on. Otherwise it shows what can be done with it.
	for (const bool on : { true, false }) {
		Settings settings = { .files_by_folder = true };
		Plugin reader;
		reader.id = reader.names["en"] = reader.notes["en"] = "notepad";
		reader.version = "0.1.0", reader.program = "notepad.xex", reader.opens = { "txt" };
		if (on)
			settings.plugins_on = { "notepad" };
		Interface some({}, languages(), "en", settings);
		some.set_drives({ { Drive::HardDrive, 0, "hdd:/", 100, 50 } });
		some.set_plugins({ reader }, {});
		for (const uint16_t button : { RB, RB, RB, A })
			(void)some.update(button);
		some.set_folder(0, "hdd:/", { { "a.txt", false, 5 }, { "b.xex", false, 5 } });
		const Request first = some.update(A);
		CHECK(first.open_plugin == (on ? "notepad" : "") && first.open_file == (on ? "hdd:/a.txt" : "") && some.b_closes() != on);
		if (!on)
			continue;
		(void)some.update(DOWN);
		CHECK(some.update(A).open_plugin.empty() && some.b_closes());
	}

	// The event log goes to a USB drive, if there's one it can go to.
	{
		Interface some({}, languages(), "en", {});
		for (const uint16_t button : { LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN })
			(void)some.update(button);
		some.set_drives({ { Drive::HardDrive, 0, "hdd:/", 100, 50 }, { Drive::Usb, 1, "usb0:/", 0, 0, true } });
		CHECK(some.update(BUTTON_Y).save_events.empty() && some.take_said() == std::vector<std::string>{ "events_no_usb" } && some.take_said().empty());
		some.set_drives({ { Drive::HardDrive, 0, "hdd:/", 100, 50 }, { Drive::Usb, 2, "usb1:/", 100, 50 } });
		CHECK(some.update(BUTTON_Y).save_events == "usb1:/" && some.take_said().empty());
	}

	// With private data hidden, the screens are the same wherever it is, and aren't otherwise. The profile always shows.
	{
		const auto draw = [&](bool hide, bool other, std::initializer_list<uint16_t> buttons, const char *profile = "Player 1") {
			const std::string url = other ? "http://10.1.2.3:8361/" : "http://192.168.0.5:8360/";
			const auto index = std::make_shared<ServerIndex>(ServerIndex{ other ? "Ana's" : "Shelf", { { .id = "z", .name = "Zebra", .system = "Xbox 360", .bytes = 1000, .files = "x.json" } } });
			Interface some({}, languages(), "en", { .ftp = true, .hide_private = hide, .covers = { url + "Covers/" }, .servers = { url } });
			some.set_library({});
			some.set_servers({ { url, GameServer::Ready, index } }, make_shelf({ { index, url } }));
			Status mine = status;
			mine.profile = profile;
			mine.ftp_address = other ? "10.1.2.4" : "192.168.0.10";
			mine.ftp_password = other ? "87654321" : "12345678";
			for (const uint16_t button : buttons)
				(void)some.update(button);
			Picture picture{ 1280, 720 };
			for (int i = 0; i < 40; i++)
				frame(some, mine, picture, 0.1f, i == 39);
			return picture.rgb;
		};
		const std::initializer_list<uint16_t> SCREENS[] = {
			{ LB, LB, DOWN, DOWN, DOWN, DOWN, A }, // General
			{ LB, LB, DOWN, DOWN, DOWN, DOWN, A, BUTTON_UP, A }, // the servers
			{ LB, LB, DOWN, DOWN, DOWN, DOWN, A, BUTTON_UP, A, A }, // one of them
			{ LB, LB, DOWN, DOWN, DOWN, DOWN, A, BUTTON_UP, BUTTON_UP, A }, // the covers
			{ LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, A }, // FTP
			{ RB, A }, // a server's game
		};
		for (const auto &screen : SCREENS) {
			CHECK(draw(true, false, screen) == draw(true, true, screen));
			CHECK(draw(false, false, screen) != draw(false, true, screen));
		}
		CHECK(draw(true, false, { BUTTON_BACK }, "Ana") != draw(true, false, { BUTTON_BACK }));
	}

	// With a download on its way nothing opens, but it offers to pause them all.
	{
		Interface some({}, languages(), "en", {});
		some.set_library(make_library(4, 1));
		some.set_plugins({ catalog[0] }, catalog);
		(void)some.update(RB);
		CHECK(some.update(A).play && !some.downloading());
		make_downloads(false);
		some.set_servers(servers, shelf);
		some.set_downloads(downloads);
		const Request held = some.update(A);
		CHECK(some.downloading() && !held.play && !held.pause_downloads);
		const Request no = some.update(A);
		CHECK(!no.pause_downloads && !no.play);
		(void)some.update(A);
		(void)some.update(RIGHT);
		CHECK(some.update(A).pause_downloads);
		CHECK(some.held_by_downloads("Something"));
		(void)some.update(BUTTON_B);
		for (Download &one : downloads)
			one.state = one.state == Download::Done ? Download::Done : Download::Paused;
		some.set_downloads(downloads);
		CHECK(!some.downloading() && some.update(A).play);
	}

	// The console goes off a minute after the last download, if that was asked for, no one says no, and no one stopped them.
	{
		Picture none{ 1280, 720 };
		const auto went = [&](bool asked, Download::State end, uint16_t then, bool copying = false) {
			Interface some({}, languages(), "en", {});
			make_downloads(false);
			some.set_servers(servers, shelf);
			some.set_downloads(downloads);
			(void)some.update(BUTTON_RIGHT_THUMB);
			if (asked) {
				(void)some.update(BUTTON_UP);
				(void)some.update(A);
			}
			if (copying)
				some.set_progress(FileProgress{});
			for (Download &one : downloads)
				one.state = one.state == Download::Done ? Download::Done : end;
			some.set_downloads(downloads);
			int off = -1;
			for (int i = 0; i < 90 && off < 0; i++) {
				if (some.update(i == 10 ? then : 0).power == Power::Off)
					off = i;
				for (int j = 0; j < 4; j++)
					frame(some, status, none, 0.25f, false);
			}
			return off;
		};
		const int alone = went(true, Download::Done, 0);
		CHECK(alone >= 59 && alone <= 62 && went(true, Download::Failed, 0) == alone);
		CHECK(went(false, Download::Done, 0) < 0 && went(true, Download::Paused, 0) < 0 && went(true, Download::Retrying, 0) < 0);
		CHECK(went(true, Download::Done, BUTTON_B) < 0 && went(true, Download::Done, A) < 0 && went(true, Download::Done, 0, true) < 0);
	}

	// A on a server's game: played from there, if it's the Xbox 360's and its address is plain, or once it came, if it's another console's.
	{
		const auto chosen = [&](const char *system, const char *path, const char *address, int downs, bool streaming = true) {
			ServerGame one{ .id = "z", .name = "Zebra", .system = system, .bytes = 1000, .files = "x.json" };
			one.path = path;
			ServerGame other = one;
			other.id = "y";
			other.name = "Yak";
			const auto index = std::make_shared<ServerIndex>(ServerIndex{ "Shelf", { one } });
			index->streaming = streaming;
			Interface some({}, languages(), "en", { .servers = { address } });
			some.set_library({});
			some.set_servers({ { address, GameServer::Ready, index } }, make_shelf({ { index, address } }));
			(void)some.update(RB);
			CHECK(!some.update(A).download);
			for (int i = 0; i < downs; i++)
				(void)some.update(DOWN);
			const Request request = some.update(A);
			std::string what = request.play_there ? "there" : request.download ? "download" : "nothing";
			if (what != "download")
				return what;
			Download coming{ address, one, Download::Running, Download::None, 0, 1000, 0, 0 }, before{ address, other, Download::Running, Download::None, 0, 1000, 0, 0 };
			some.set_downloads({ before, coming });
			before.state = Download::Done;
			some.set_downloads({ before, coming });
			coming.state = Download::Done;
			some.set_downloads({ before, coming });
			CHECK(!some.update(0).play);
			Game here;
			here.name = "Zebra";
			here.path = std::string("hdd:/") + path;
			some.set_library({ here });
			const Request then = some.update(0);
			CHECK(!some.update(0).play);
			return what + (then.play ? " and play" : "");
		};
		CHECK(chosen("Xbox 360", "Games/Zebra/default.xex", "http://192.168.0.5:8360/", 0) == "there");
		CHECK(chosen("Xbox 360", "Games/Zebra/default.xex", "http://192.168.0.5:8360/", 1) == "download");
		CHECK(chosen("Xbox 360", "Games/Zebra/default.xex", "https://example.com/", 0) == "download");
		CHECK(chosen("Xbox 360", "Games/Zebra/default.xex", "http://192.168.0.5:8360/", 0, false) == "download");
		CHECK(chosen("NES", "Roms/nes/zebra.nes", "http://192.168.0.5:8360/", 0) == "download and play");
		CHECK(chosen("NES", "Roms/nes/zebra.nes", "http://192.168.0.5:8360/", 1) == "download");
	}

	// What an assistant changes: the same the screens can, and nothing it makes no sense of.
	{
		Interface some({}, languages(), "en", {});
		CHECK(some.change("games.layout", "\"list\"")->save_settings && some.settings().layout == Layout::List);
		CHECK(some.change("home.side", "\"favorites\"") && some.change("language", "\"pt-BR\"") && some.language() == "pt-BR");
		CHECK(some.change("auto_update", "true") && some.change("check_updates", "false") && !some.settings().auto_update);
		CHECK(some.change("time_zone", "-180") && some.settings().time_zone == -180 && some.change("time_zone", "null") && some.settings().time_zone == Settings::CONSOLES_ZONE);
		CHECK(some.change("theme.accent", "\"#FF8800\"")->save_theme && some.theme().accent == 0xFF8800 && some.change("theme.corner_radius", "0") && !some.theme().corner_radius);
		CHECK(some.change("theme.background", "\"#FFFFFF\"") && contrast(some.theme().surface, 0xFFFFFF) > 4.5);
		const Settings before = some.settings();
		const Theme theme = some.theme();
		for (const auto &[name, value] : std::initializer_list<std::pair<const char *, const char *>>{ { "games.layout", "\"other\"" }, { "games.layout", "1" }, { "games", "1" }, { "none", "1" }, { "", "" },
				 { "ftp", "true" }, { "assistants", "false" }, { "covers", "\"https://example.com/\"" }, { "language", "\"xx\"" }, { "time_zone", "7" }, { "servers", "[]" }, { "games.reversed", "tru" },
				 { "theme.corner_radius", "99" }, { "theme.accent", "\"red\"" }, { "theme.surface", "\"#FFFFFF\"" }, { "theme.version", "9" } })
			CHECK(!some.change(name, value));
		CHECK(some.settings() == before && some.theme() == theme);
		CHECK(some.change_theme(R"({"name":"Mine","accent":"#123456","background":"#FFFFFF"})")->save_theme && some.theme().name == "Mine" && contrast(some.theme().background_top, 0xFFFFFF) > 4.5);
		CHECK(!some.change_theme("[]") && !some.change_theme("") && !some.use_theme("None") && some.use_theme("Terminal") && some.theme().corner_radius == 0);
		CHECK(!some.keep_theme("Terminal") && !some.keep_theme("../x") && some.keep_theme("Green")->keep_theme->file == "Green" && some.theme().name == "Green");
		CHECK(some.keep_theme(std::string(60, 'a'))->keep_theme->file.size() == 36);
		// Going along them shows each, A chooses it and leaving brings back the one there was.
		Interface walk({}, languages(), "en", {});
		const auto press = [&](std::initializer_list<uint16_t> buttons) {
			Request all;
			for (const uint16_t one : buttons) {
				const Request request = walk.update(one);
				all.save_theme |= request.save_theme, all.list_themes |= request.list_themes;
				if (!request.remove_theme.empty())
					all.remove_theme = request.remove_theme;
			}
			return all;
		};
		CHECK(press({ LB, LB, DOWN, A }).list_themes);
		CHECK(!press({ RIGHT }).save_theme && walk.theme().name == "Zorin");
		CHECK(!press({ BUTTON_B }).save_theme && walk.theme() == Theme{});
		CHECK(press({ A, RIGHT, RIGHT, A }).save_theme && walk.theme().name == "Ubuntu" && !press({ DOWN, BUTTON_B }).save_theme && walk.theme().name == "Ubuntu");
		walk.set_themes({ { { .name = "Mine" }, "x/Mine.json" } });
		// Only the user's can be deleted, and after a question.
		CHECK(press({ A, BUTTON_Y, RIGHT, A }).remove_theme.empty());
		Interface mine({ .name = "Mine" }, languages(), "en", {});
		mine.set_themes({ { { .name = "Mine" }, "x/Mine.json" } });
		std::string removed;
		for (const uint16_t one : { LB, LB, DOWN, A, uint16_t{ BUTTON_Y }, RIGHT, A })
			removed += mine.update(one).remove_theme;
		CHECK(removed == "x/Mine.json");
		// A look that's in no file gets one before another takes its place, or there's a question if there's no room.
		{
			Interface own({ .accent = 0x123456 }, languages(), "en", {});
			const Request kept = *own.use_theme("Ubuntu");
			CHECK(kept.save_theme && kept.keep_theme->theme.accent == 0x123456 && kept.keep_theme->file == "My look" && own.theme().name == "Ubuntu");
			CHECK(!own.use_theme("Zorin")->keep_theme);
			Interface full({ .accent = 0x123456 }, languages(), "en", {});
			std::vector<ThemeFile> six;
			for (int i = 0; i < 6; i++)
				six.push_back({ { .name = "S" + std::to_string(i) }, "x" });
			full.set_themes(six);
			for (const uint16_t one : { LB, LB, DOWN, A, RIGHT, A })
				CHECK(!full.update(one).save_theme);
			CHECK(!full.update(RIGHT).save_theme && full.update(A).save_theme && full.theme().name == "Zorin");
		}
		// What's put together in Look can be a theme once A confirms it, and not while it's only shown.
		{
			Interface own({}, languages(), "en", {});
			const auto last = [&](std::initializer_list<uint16_t> buttons) {
				Request request;
				for (const uint16_t one : buttons)
					request = own.update(one);
				return request;
			};
			(void)last({ LB, LB, DOWN, A, DOWN, DOWN, DOWN, RIGHT });
			CHECK(!last({ BUTTON_X, BUTTON_START }).keep_theme && own.theme().accent == 0x5AA9FF);
			CHECK(last({ A }).save_theme);
			// A letter, and that's its name.
			const auto kept = last({ BUTTON_X, A, BUTTON_START }).keep_theme;
			CHECK(kept && kept->file.size() == 1 && kept->theme.accent == 0x5AA9FF && own.theme().name == kept->file);
		}
		// Twelve in all. Then it's one in place of another, and the files that don't fit aren't touched.
		std::vector<ThemeFile> many;
		for (int i = 0; i < 9; i++)
			many.push_back({ { .name = "T" + std::to_string(i) }, "x/" + std::to_string(i) });
		mine.set_themes(many);
		CHECK(!mine.keep_theme("New") && mine.keep_theme("T0") && !mine.remove_theme("T8") && !mine.remove_theme("Zorin") && mine.remove_theme("T1")->remove_theme == "x/1");
		many.resize(2);
		mine.set_themes(many);
		CHECK(mine.keep_theme("New").has_value());
		CHECK(some.change_address(true, true, "me:secret@192.168.0.5:8360")->look_at_servers && !some.change_address(true, true, "me:secret@192.168.0.5:8360"));
		CHECK(some.change_address(false, true, "https://example.com/{id}.png")->look_for_covers && !some.change_address(false, true, "ftp://x"));
		const std::string told = some.told();
		CHECK(!told.contains("secret") && !told.contains('\n') && told.contains("192.168.0.5:8360") && told.contains("example.com/{id}.png") && told.contains(R"("layout":"list")") && told.contains(R"("languages":["en",)"));
		CHECK(!some.change_address(true, false, "other") && some.change_address(true, false, "http://192.168.0.5:8360/") && some.settings().servers.empty());
		CHECK(some.change_address(false, false, "example.com/{id}.png") && some.settings().covers.empty());
		Plugin plugin;
		plugin.id = "one";
		plugin.names = { { "en", "One" } };
		plugin.program = "one.xex";
		some.set_plugins({}, { plugin });
		CHECK(!some.change_plugin("ON", "one") && !some.change_plugin("OPEN", "one") && some.change_plugin("INSTALL", "one")->install_plugin == "one");
		some.set_plugins({ plugin }, { plugin });
		CHECK(!some.change_plugin("OPEN", "one") && !some.change_plugin("OFF", "one") && !some.change_plugin("ON", "two") && !some.change_plugin("INSTALL", "one"));
		CHECK(some.change_plugin("ON", "one")->save_settings && some.change_plugin("OPEN", "one")->open_plugin == "one" && some.change_plugin("REMOVE", "one")->remove_plugin == "one");
	}

	{
		// A server's game can be brought from the layout that comes, which is the showcase.
		Interface some({}, languages(), "pt-BR", {});
		some.set_drives(drives);
		some.set_library(make_library(3, 0));
		some.set_servers(servers, make_shelf({}));
		some.set_servers(servers, shelf);
		CHECK(some.settings().layout == Layout::Showcase);
		(void)some.update(BUTTON_RIGHT_SHOULDER);
		bool brought = false;
		for (int i = 0; i < 12 && !brought; i++) {
			if (const Request request = some.update(BUTTON_A); !request.play)
				brought = some.update(BUTTON_A).download.has_value();
			if (!brought)
				(void)some.update(BUTTON_RIGHT);
		}
		CHECK(brought);
	}

	{
		// The fan goes by steps, from the console's own control to the most, and back.
		Interface some({}, languages(), "en", {});
		for (const uint16_t one : { BUTTON_LEFT_SHOULDER, BUTTON_LEFT_SHOULDER, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_A, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN })
			(void)some.update(one);
		CHECK(!some.settings().fan);
		const Request first = some.update(BUTTON_RIGHT);
		CHECK(some.settings().fan == FAN_LEAST && first.save_settings && first.sound == Sound::Move);
		for (int i = 0; i < 9; i++)
			(void)some.update(BUTTON_RIGHT);
		const Request last = some.update(BUTTON_RIGHT);
		CHECK(some.settings().fan == FAN_MOST && !last.save_settings && last.sound == Sound::None);
		for (int i = 0; i < 6; i++)
			(void)some.update(BUTTON_LEFT);
		CHECK(!some.settings().fan);
		(void)some.update(BUTTON_LEFT);
		// Out of the section by now.
		CHECK(!some.update(BUTTON_LEFT).save_settings && some.update(BUTTON_LEFT_SHOULDER).sound == Sound::Tab && some.update(BUTTON_B).sound == Sound::Back);
		Interface quiet({}, languages(), "en", { .sounds = SoundStyle::Off });
		CHECK(quiet.update(BUTTON_LEFT_SHOULDER).sound == Sound::None);
	}

	{
		// In kids mode there's only what's for them, and only the PIN leads out.
		Interface some({}, languages(), "en", {});
		std::vector<Game> all = make_library(6, 2);
		for (Game &game : all)
			game.kids = false;
		some.set_library(all);
		const auto press = [&](std::initializer_list<uint16_t> buttons) {
			Request last;
			for (const uint16_t one : buttons) {
				last = some.update(one);
				if (const auto game = std::find_if(all.begin(), all.end(), [&](const Game &g) { return g.path == last.kids_game; }); game != all.end())
					game->kids = !game->kids;
				if (last.list_library || !last.kids_game.empty())
					some.set_library(all);
			}
			return last;
		};
		// With no game chosen it can't be turned on.
		CHECK(!press({ LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, A, A }).save_settings && !some.settings().kids);
		CHECK(!press({ A }).kids_game.empty() && some.update(BUTTON_Y).kids_all == true);
		// The keys start at 5. It's asked twice, and a different one doesn't count.
		CHECK(!press({ BUTTON_UP, A, A, A, A, A, RIGHT, A, A, A, A }).save_settings && !some.settings().kids);
		CHECK(press({ A, A, A, A, A, A, A, A, A }).save_settings && some.settings().kids && some.tab() == Interface::Home);
		CHECK(some.recent().size() == 1 && parse_settings(write_settings(some.settings())) == some.settings() && !some.told().contains("kids_pin"));
		for (int i = 0; i < 5; i++)
			CHECK((void(press({ i % 2 ? LB : RB })), some.tab() <= Interface::Games));
		const Request tried = press({ RB, BUTTON_X });
		CHECK(tried.favorite.empty() && press({ BUTTON_Y, BUTTON_START, BUTTON_RIGHT_THUMB, A }).play && press({ A }).play->kids);
		CHECK(!some.change("kids", "false") && !some.change("kids_pin", "\"\"") && some.settings().kids);
		// A wrong one, and after five it waits.
		for (int i = 0; i < 5; i++)
			CHECK(!press(i ? std::initializer_list<uint16_t>{ RIGHT, A, A, A, A } : std::initializer_list<uint16_t>{ BUTTON_BACK, A, RIGHT, A, A, A, A }).save_settings && some.settings().kids);
		CHECK(!press({ A, A, A, A }).save_settings && some.settings().kids);
		Picture none{ 1280, 720 };
		frame(some, status, none, 31, false);
		CHECK(press({ A, A, A, A }).save_settings && !some.settings().kids && some.recent().size() > 1);
		// Turned on again, it's the same PIN.
		CHECK(press({ LB, LB, DOWN, DOWN, DOWN, DOWN, DOWN, A, BUTTON_UP }).play == nullptr);
	}
	{
		// What's for accessibility is only drawn: the theme stays the user's.
		Interface some({ .accent = 0x0000FF }, languages(), "en", { .high_contrast = true, .less_motion = true, .safe_colors = true });
		Picture none{ 1280, 720 };
		frame(some, status, none, 0.016f, false);
		CHECK(some.theme().accent == 0x0000FF && some.theme().transition == Theme{}.transition);
		for (uint32_t color = 0; color < 0x1000000; color += 0x012F1D) {
			const Theme seen = high_contrast({ .accent = color });
			const Theme safe = safe_colors({ .accent = color });
			const Hsv hue = hsv_of(safe.accent);
			CHECK(safe.accent == SAFE_BLUE || (safe.accent == color && (hue.saturation < 0.13f || (hue.hue >= 195 && hue.hue <= 245))));
			CHECK(contrast(seen.accent, seen.surface) >= 7 && contrast(seen.accent, text_color_on(seen.accent)) >= 4.5);
		}
	}

	std::mt19937 random(360);
	Picture picture{ 1280, 720 };
	Interface interface({}, languages(), "pt-BR", { .layout = Layout::Covers });
	interface.set_drives(drives);
	const uint16_t BUTTONS[] = { BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT, BUTTON_A, BUTTON_B, BUTTON_LEFT_SHOULDER,
		BUTTON_RIGHT_SHOULDER, BUTTON_START, BUTTON_Y, BUTTON_X, BUTTON_BACK, BUTTON_LEFT_THUMB, BUTTON_RIGHT_THUMB };
	std::optional<FileProgress> progress;
	size_t jobs = 0;
	size_t started = 0, changes = 0, asked = 0;
	make_downloads(false);
	for (int i = 0; i < 20000; i++) {
		if (i % 100 == 0)
			interface.set_library(make_library(random() % 40, random() % 10));
		uint16_t pressed = 0;
		for (unsigned j = 0; j <= random() % 3; j++)
			pressed |= BUTTONS[random() % std::size(BUTTONS)];
		const Request request = interface.update(pressed);
		if (request.play) {
			CHECK(!request.play->name.empty() && request.play->path.starts_with("hdd:/"));
			started++;
		}
		answer(interface, request);
		if (request.list_library)
			interface.set_library(make_library(random() % 40, random() % 10));
		if (i % 250 == 0) {
			interface.set_servers(i % 500 ? servers : std::vector<GameServer>{}, i % 500 ? shelf : make_shelf({}));
			downloads[0].state = static_cast<Download::State>(random() % 6);
			downloads[0].error = static_cast<Download::Error>(random() % 7);
			interface.set_downloads(i % 750 ? downloads : std::vector<Download>{});
		}
		asked += request.download.has_value();
		if (request.job) {
			CHECK(!progress && !request.job->items.empty());
			jobs++;
			progress = FileProgress{ .done = 0, .total = 100, .name = "Rally" };
		}
		if (progress) {
			progress->done += 5;
			progress->finished = progress->done >= 100 || request.cancel_job;
			progress->error = static_cast<FileError>(random() % 8);
			interface.set_progress(progress);
			if (progress->finished)
				progress.reset();
		}
		CHECK(!request.save_theme || parse_theme(write_theme(interface.theme())) == interface.theme());
		if (i % 500 == 0)
			interface.set_drives(i % 1000 ? drives : std::vector<Drive>(drives.begin(), drives.begin() + 2));
		CHECK(request.favorite.empty() || request.favorite.starts_with("hdd:/"));
		CHECK(!request.save_settings || parse_settings(write_settings(interface.settings())) == interface.settings());
		changes += request.save_settings;
		if (i % 20 == 0)
			frame(interface, status, picture, 0.016f, false);
	}
	CHECK(started > 100 && changes > 100 && jobs > 10);
	const ImDrawData *const data = ImGui::GetDrawData();
	printf("%zu games started, %zu file jobs, %zu downloads, %d vertices in the last frame\n", started, jobs, asked, data->TotalVtxCount);
	if (save_costs)
		CHECK(costs.save());
	else if (costs_wanted)
		CHECK(costs.compare() == 0);
	printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
	return failures ? 1 : 0;
}
