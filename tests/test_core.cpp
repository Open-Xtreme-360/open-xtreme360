// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unistd.h>
#include <map>
#include <vector>

#include <cJSON.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/ecp.h>
#include <mbedtls/entropy.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

#include "core/clock.h"
#include "core/xbe.h"
#include "core/aurora_art.h"
#include "core/cover.h"
#include "core/cover_address.h"
#include "pad/mapping.h"
#include "core/event_log.h"
#include "core/file.h"
#include "core/kept_file.h"
#include "core/files.h"
#include "core/language.h"
#include "core/library.h"
#include "core/library_worker.h"
#include "core/navigation.h"
#include "core/package.h"
#include "core/picture.h"
#include "core/drive_health.h"
#include "core/pin.h"
#include "services/save_backup.h"
#include "core/playtime.h"
#include "core/plugin.h"
#include "core/qr_code.h"
#include "pad/models.h"
#include "core/release_notes.h"
#include "core/saved_library.h"
#include "core/search.h"
#include "core/settings.h"
#include "core/sounds.h"
#include "core/shelf.h"
#include "core/speed_history.h"
#include "core/storage_check.h"
#include "core/support.h"
#include "core/theme.h"
#include "core/xex.h"
#include "services/assistants.h"
#include "services/ftp.h"
#include "services/downloads.h"
#include "services/game_servers.h"
#include "services/plugin_store.h"
#include "services/updater.h"

using namespace x360;
namespace fs = std::filesystem;

static int failures;
#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

using Buffer = std::vector<uint8_t>;

static void put32(Buffer &data, size_t offset, uint32_t value)
{
	for (size_t i = 0; i < 4; i++)
		data[offset + i] = static_cast<uint8_t>(value >> (24 - 8 * i));
}

static void put_text(Buffer &data, size_t offset, std::u16string_view text)
{
	for (const char16_t c : text) {
		data[offset++] = static_cast<uint8_t>(c >> 8);
		data[offset++] = static_cast<uint8_t>(c);
	}
}

static Buffer make_xex(uint32_t title_id)
{
	Buffer data(0x100);
	put32(data, 0, 0x58455832);
	put32(data, 0x14, 2);
	put32(data, 0x18, 0x000183FF);
	put32(data, 0x1C, 0x80);
	put32(data, 0x20, 0x00040006);
	put32(data, 0x24, 0x40);
	put32(data, 0x40, 0x11223344);
	put32(data, 0x4C, title_id);
	data[0x52] = 1;
	data[0x53] = 2;
	return data;
}

static Buffer make_package(uint32_t type, uint32_t title_id, std::u16string_view name)
{
	Buffer data(PACKAGE_HEADER_BYTES);
	memcpy(data.data(), "LIVE", 4);
	put32(data, 0x344, type);
	put32(data, 0x350, 5000);
	put32(data, 0x354, 0xAABBCCDD);
	put32(data, 0x360, title_id);
	data[0x366] = 1;
	data[0x367] = 1;
	put_text(data, 0x411, name);
	put32(data, 0x1712, 16);
	put32(data, 0x171A, 0x89504E47);
	return data;
}

static void write(const fs::path &path, const Buffer &data)
{
	fs::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(data.data()),
		static_cast<std::streamsize>(data.size()));
}

static void test_xex()
{
	const Buffer data = make_xex(0x415608C3);
	const auto xex = read_xex_identity(data);
	CHECK(xex && xex->title_id == 0x415608C3 && xex->media_id == 0x11223344 && xex->disc == 1 && xex->disc_count == 2);
	// Cut anywhere, it never reads past the end.
	for (size_t size = 0; size < 0x58; size++)
		CHECK(!read_xex_identity(Buffer(data.begin(), data.begin() + static_cast<long>(size))));
	Buffer bad = data;
	put32(bad, 0x14, 0xFFFFFFFF);
	put32(bad, 0x24, 0xFFFFFFF0);
	CHECK(!read_xex_identity(bad));
	bad = data;
	bad[0] = 'M';
	CHECK(!read_xex_identity(bad));
}

static void test_package()
{
	const Buffer data = make_package(0xD0000, 0x584108A9, u"Maré \U0001F3AE\u0007 Alta");
	const auto package = read_package(data);
	CHECK(package && package->title_id == 0x584108A9 && package->content_type == 0xD0000);
	CHECK(package && package->name == "Maré 🎮 Alta");
	CHECK(package && package->size_bytes == 5000 && package->thumbnail.size() == 16);
	for (size_t size = 0; size < 0x171A; size += 7)
		CHECK(!read_package(Buffer(data.begin(), data.begin() + static_cast<long>(size))));
	const auto cut = read_package(Buffer(data.begin(), data.begin() + 0x171E));
	CHECK(cut && cut->thumbnail.empty());

	Buffer bad = data;
	put32(bad, 0x1712, 0xFFFFFFFF);
	CHECK(read_package(bad) && read_package(bad)->thumbnail.empty());
	bad = make_package(0x7000, 1, {});
	put_text(bad, 0x511, u"\xD800" u"Second language");
	CHECK(read_package(bad) && read_package(bad)->name == "Second language");
	// A name that fills its field has no terminator.
	bad = make_package(0x7000, 1, std::u16string(0x80, u'x'));
	CHECK(read_package(bad) && read_package(bad)->name.size() == 0x80);
}

static void test_library()
{
	const fs::path root = fs::temp_directory_path() / "xtreme360-test-library";
	fs::remove_all(root);
	write(root / "Games/zebra/default.xex", make_xex(3));
	write(root / "Games/Última/default.xex", make_xex(4));
	write(root / "Games/ultra/default.xex", make_xex(5));
	write(root / "Games/Broken/default.xex", Buffer(10));
	fs::create_directories(root / "Games/Empty");
	write(root / "Apps/Player/Player.XEX", make_xex(6));
	write(root / "Apps/Player/readme.txt", Buffer(5));
	write(root / "Apps/Emulator/Emulator-v0.32/default.xex", make_xex(7));
	write(root / "Apps/Discs/Disc 1/default.xex", make_xex(8));
	write(root / "Apps/Discs/Disc 2/default.xex", make_xex(8));
	write(root / "Apps/Unclear/a.xex", make_xex(9));
	write(root / "Apps/Unclear/b.xex", make_xex(9));
	const auto apps = scan_library({ { (root / "Apps").string() }, {} });
	CHECK(apps.size() == 4);
	if (apps.size() == 4) {
		CHECK(apps[0].name == "Discs, Disc 1" && apps[1].name == "Discs, Disc 2");
		CHECK(apps[2].name == "Emulator" && apps[2].path.ends_with("Emulator-v0.32/default.xex"));
		CHECK(apps[3].name == "Player" && apps[3].path.ends_with("Player.XEX") && apps[3].title_id == 6);
	}
	const fs::path content = root / "Content/0000000000000000";
	write(content / "00000001/00007000/ABCD", make_package(0x7000, 1, u"alpha"));
	write(content / "00000001/00007000/ABCD.data/Data0000", Buffer(64));
	write(content / "00000002/000D0000/EF01", make_package(0xD0000, 2, {}));
	write(content / "00000002/000B0000/UPDATE", make_package(0xB0000, 2, u"Update"));

	const auto games = scan_library({ { (root / "Games").string(), (root / "Missing").string() }, { content.string() } });
	CHECK(games.size() == 5);
	if (games.size() == 5) {
		CHECK(games[0].name == "alpha" && games[0].kind == GameKind::GameOnDemand && games[0].title_id == 1);
		CHECK(games[1].name == "EF01" && games[1].kind == GameKind::Arcade);
		CHECK(games[2].name == "Última" && games[3].name == "ultra");
		CHECK(games[4].name == "zebra" && games[4].kind == GameKind::Folder && games[4].path.ends_with("default.xex"));
	}
	fs::remove_all(root);
}

static Buffer read_file(const fs::path &path)
{
	std::ifstream file(path, std::ios::binary);
	return { std::istreambuf_iterator<char>(file), {} };
}

static std::string order_of(std::vector<Game> games, SortOrder order, bool reversed, bool favorites_first = false)
{
	sort_games(games, order, reversed, favorites_first);
	std::string names;
	for (const Game &game : games)
		names += game.name;
	return names;
}

static void test_sort()
{
	std::vector<Game> games(4);
	const char *const names[] = { "b", "A", "d", "C" };
	for (size_t i = 0; i < 4; i++)
		games[i].name = names[i];
	games[0].last_played = 100;
	games[2].last_played = 200;
	games[1].play_minutes = 7;
	games[3].play_minutes = 7;
	games[0].size_bytes = 5'000'000'000;
	games[3].size_bytes = 1;
	games[3].favorite = true;
	CHECK(order_of(games, SortOrder::Name, false) == "AbCd" && order_of(games, SortOrder::Name, true) == "dCbA");
	CHECK(order_of(games, SortOrder::LastPlayed, false) == "dbAC" && order_of(games, SortOrder::LastPlayed, true) == "bdAC");
	CHECK(order_of(games, SortOrder::PlayTime, false) == "ACbd");
	CHECK(order_of(games, SortOrder::Size, false) == "bCAd" && order_of(games, SortOrder::Size, true) == "CbAd");
	CHECK(order_of(games, SortOrder::Name, false, true) == "CAbd" && order_of(games, SortOrder::Name, true, true) == "CdbA");
}

static void test_theme()
{
	Theme theme;
	theme.name = "Noite \"azul\"";
	theme.accent = 0x5AA9FF;
	theme.corner_radius = 0;
	theme.shadow = 100;
	CHECK(parse_theme(write_theme(theme)) == theme);

	for (const char *const bad : { "", "null", "[1,2]", "{", "\"text\"", "{\"accent\":5,\"corner_radius\":\"big\"}",
			 "{\"accent\":\"#12345\",\"surface\":\"red\",\"name\":\"\"}", "{\"accent\":\"#GGGGGG\"}" })
		CHECK(parse_theme(bad) == Theme{});
	CHECK(parse_theme("{\"corner_radius\":999,\"shadow\":-5}").corner_radius == 32);
	CHECK(parse_theme("{\"corner_radius\":999,\"shadow\":-5}").shadow == 0);
	CHECK(parse_theme("{\"corner_radius\":1e999}").corner_radius <= 32);
	CHECK(parse_theme(std::string(100000, '[')) == Theme{});
	std::string wide = "a";
	for (int i = 0; i < 60; i++)
		wide += "é";
	CHECK(parse_theme("{\"name\":\"" + wide + "\"}").name.size() == 63);

	const Settings settings = { Layout::List, CoverSize::Large, SortOrder::PlayTime, true, true };
	CHECK(parse_settings(write_settings(settings)) == settings);
	for (const char *const bad : { "", "[]", "{\"games\":3}", "{\"games\":{\"layout\":\"x\",\"size\":9,\"sort\":null,\"reversed\":1}}" })
		CHECK(parse_settings(bad) == Settings{});

	CHECK(text_color_on(0xFFFFFF) == 0x000000 && text_color_on(0x4CCB6C) == 0x000000);
	CHECK(text_color_on(0x000000) == 0xFFFFFF && text_color_on(0x264A94) == 0xFFFFFF);
	// Those to choose from can all be read, have names of their own, and are the same once kept.
	for (const ThemeFile &one : own_themes()) {
		CHECK(readable(one.theme) == one.theme && parse_theme(write_theme(one.theme)) == one.theme && one.file.empty());
		CHECK(contrast(0xF3F5F4, one.theme.surface) > 7 && contrast(one.theme.accent, one.theme.surface) > 3);
		CHECK(std::count_if(own_themes().begin(), own_themes().end(), [&](const ThemeFile &other) { return other.theme.name == one.theme.name; }) == 1);
	}
	CHECK(own_themes()[0].theme == Theme{});
	const fs::path folder = fs::temp_directory_path() / ("x360-themes-" + std::to_string(getpid()));
	fs::create_directories(folder / "other.json");
	CHECK(save_file((folder / "b.json").string(), R"({"accent":"#FF0000","surface":"#FFFFFF"})"));
	CHECK(save_file((folder / "a.json").string(), R"({"name":"Z"})") && save_file((folder / "c.json").string(), "no"));
	const std::vector<ThemeFile> read = read_themes(folder.string());
	CHECK(read.size() == 2 && read[0].theme.name == "Z" && read[1].theme.name == "b" && read[1].theme.accent == 0xFF0000 && contrast(0xFFFFFF, read[1].theme.surface) > 7);
	CHECK(read_themes((folder / "none").string()).empty());
	fs::remove_all(folder);
}

static std::string read_text_file(const fs::path &path)
{
	std::ifstream file(path, std::ios::binary);
	return { std::istreambuf_iterator<char>(file), {} };
}

static void test_language()
{
	const Language english = parse_language(R"({"a":"Free: {0}","b":"{1} of {0}","n":5,"empty":""})");
	const Language other = parse_language(R"({"a":"Livre: {0}"})");
	const Texts texts(english, other);
	CHECK(texts.get("a", { "3 GB" }) == "Livre: 3 GB");
	CHECK(texts.get("b", { "x", "{0}" }) == "{0} of x");
	CHECK(texts.get("b", { "x" }) == "{1} of x");
	CHECK(texts.get("missing") == "missing" && texts.get("n") == "n" && texts.get("empty") == "empty");
	CHECK(parse_language("").empty() && parse_language("[]").empty() && parse_language("{").empty());
}

// Every file in lang/, so a translation is checked by its pull request. A missing text shows in English, so it's only
// counted; what's wrong fails.
static void test_language_files(const fs::path &folder)
{
	const Language english = parse_language(read_text_file(folder / "en.json"));
	CHECK(!english.empty());
	for (const fs::directory_entry &entry : fs::directory_iterator(folder)) {
		if (entry.path().extension() != ".json")
			continue;
		const Language language = parse_language(read_text_file(entry.path()));
		const std::vector<std::string> problems = check_language(english, language);
		for (const std::string &problem : problems)
			printf("%s: %s\n", entry.path().filename().c_str(), problem.c_str());
		CHECK(problems.empty());
		printf("%s: %zu of %zu texts\n", entry.path().filename().c_str(), language.size(), english.size());
	}
}

static Game make_game(std::string path, uint32_t title_id, uint32_t play_minutes)
{
	Game game;
	game.name = "Ação \"" + path + "\"";
	game.path = std::move(path);
	game.title_id = title_id;
	game.play_minutes = play_minutes;
	return game;
}

static void test_saved_library()
{
	SavedLibrary known;
	known.games = { make_game("a", 0xFFFFFFFE, 10), make_game("b", 2, 20), make_game("usb/c", 3, 30), make_game("d", 4, 0) };
	known.games[0].favorite = known.games[0].kids = true;
	known.games[0].kind = GameKind::Arcade;
	known.games[0].last_played = 1798743662;
	known.games[0].size_bytes = 7838695424;
	known.games[1].size_bytes = 5;

	const SavedLibrary read = parse_library(write_library(known));
	CHECK(read.games.size() == 4 && read.away.empty());
	if (read.games.size() == 4) {
		const Game &a = read.games[0];
		CHECK(a.kind == GameKind::Arcade && a.name == known.games[0].name && a.path == "a" && a.title_id == 0xFFFFFFFE);
		CHECK(a.favorite && a.kids && a.last_played == 1798743662 && a.size_bytes == 7838695424 && a.play_minutes == 10);
	}

	// b moved, the USB drive is out, d is gone with nothing to remember, and another game took a's folder.
	const SavedLibrary merged = merge_library({ make_game("a", 9, 0), make_game("new/b", 2, 0) }, known);
	CHECK(merged.games.size() == 2 && merged.games[0].play_minutes == 0 && !merged.games[0].favorite);
	CHECK(merged.games.size() == 2 && merged.games[1].play_minutes == 20 && merged.games[1].size_bytes == 5);
	CHECK(merged.away.size() == 2 && merged.away[0].path == "a" && merged.away[1].path == "usb/c");

	// Everything's back, after a trip through the file.
	const SavedLibrary back = merge_library({ make_game("a", 0xFFFFFFFE, 0), make_game("usb/c", 3, 0) },
		parse_library(write_library(merged)));
	CHECK(back.games.size() == 2 && back.games[0].favorite && back.games[1].play_minutes == 30);
	CHECK(back.away.size() == 1 && back.away[0].path == "new/b");

	// Two copies of one game: which one moved can't be known, so neither takes the other's time.
	const SavedLibrary copies = merge_library({ make_game("x", 2, 0), make_game("y", 2, 0) }, known);
	CHECK(copies.games[0].play_minutes == 0 && copies.games[1].play_minutes == 0);

	for (const char *const bad : { "", "{", "[]", "{\"games\":7}", "{\"games\":[7,{},{\"kind\":\"folder\",\"name\":\"n\"}]}" })
		CHECK(parse_library(bad).games.empty());
	const SavedLibrary odd = parse_library(
		R"({"games":[{"kind":"god","name":"n","path":"p","title_id":-1,"disc":999,"size":1e300,"play_minutes":"x"}]})");
	CHECK(odd.games.size() == 1 && odd.games[0].title_id == 0 && odd.games[0].disc == 0 && odd.games[0].size_bytes == 0);
	const std::string whole = write_library(known);
	for (size_t size = 0; size < whole.size(); size++)
		(void)parse_library(std::string_view(whole).substr(0, size));

	const fs::path folder = fs::temp_directory_path() / "xtreme360-saved";
	fs::create_directories(folder);
	const std::string path = (folder / "library.json").string();
	CHECK(save_file(path, "one") && save_file(path, whole) && load_file(path, 1 << 20) == whole);
	// Past 2 GB the console's sizes come negative, and going there takes steps.
	CHECK(file_bytes(int32_t{ -1532850176 }) == 2'762'117'120 && file_bytes(int32_t{ 5 }) == 5 && file_bytes(int64_t{ 2'762'117'120 }) == 2'762'117'120);
	{
		const std::string large = path + ".large";
		const int file = open(large.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
		CHECK(seek_to(file, 2'762'117'120) && write(file, "end", 3) == 3 && fs::file_size(large) == 2'762'117'123 && seek_to(file, 1) && lseek(file, 0, SEEK_CUR) == 1);
		close(file);
		fs::remove(large);
	}
	CHECK(load_file(path, 10).empty() && load_file(path + ".none", 10).empty() && !fs::exists(path + ".part0"));
	CHECK(!save_file((folder / "missing" / "library.json").string(), "x"));
	fs::remove_all(folder);
}

static std::optional<std::vector<Game>> wait_for_scan(LibraryWorker &worker)
{
	for (int i = 0; i < 2000; i++) {
		if (auto games = worker.take_scan())
			return games;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return std::nullopt;
}

static bool placed;

static void test_library_worker()
{
	const fs::path root = fs::temp_directory_path() / "xtreme360-worker";
	fs::remove_all(root);
	for (uint32_t i = 1; i <= 300; i++)
		write(root / "Games" / ("Game " + std::to_string(i)) / "default.xex", make_xex(i));
	const std::string file = (root / "library.json").string();
	const LibraryRoots roots{ { (root / "Games").string() }, {} };
	SavedLibrary library;
	{
		LibraryWorker worker(file, [] { placed = true; });
		CHECK(!worker.take_scan());
		worker.scan(roots);
		const auto games = wait_for_scan(worker);
		CHECK(placed && games && games->size() == 300 && !worker.take_scan());
		if (!games)
			return;
		library = merge_library(*games, {});
		// Saves that pile up end with the newest, even if the worker goes at once.
		for (uint32_t i = 1; i <= 50; i++) {
			library.games[0].play_minutes = i;
			worker.save(library);
		}
	}
	CHECK(load_file(file, LIBRARY_BYTES_MAX) == write_library(library));
	std::string order;
	{
		write(root / "Games" / "Game 1" / "more" / "data.bin", Buffer(1000));
		LibraryWorker worker(file);
		worker.post([&] { order += "a"; });
		worker.post([&] { order += "b"; });
		worker.save_text(file + ".settings", "old");
		worker.save_text(file + ".settings", "new");
		const std::string game = (root / "Games" / "Game 1" / "default.xex").string();
		worker.measure({ .title_id = 1, .name = "Game 1", .path = game }, true);
		std::optional<std::pair<std::string, uint64_t>> measured;
		for (int i = 0; i < 2000 && !(measured = worker.take_measure()); i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		CHECK(measured && measured->first == game && measured->second == 1000 + make_xex(1).size());
	}
	CHECK(load_file(file + ".settings", 100) == "new" && order == "ab");

	// The same library isn't written again, which spares the internal memory.
	const auto written = fs::last_write_time(file);
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	{
		LibraryWorker worker(file);
		worker.save(library);
	}
	CHECK(fs::last_write_time(file) == written);

	// Leaving in the middle of a scan neither waits for all of it nor hands over a part.
	for (int i = 0; i < 50; i++) {
		LibraryWorker worker(file);
		worker.scan(roots);
		std::this_thread::sleep_for(std::chrono::microseconds(i * 40));
		const auto games = worker.take_scan();
		CHECK(!games || games->size() == 300);
	}
	const std::atomic<bool> stop = true;
	CHECK(scan_library(roots, &stop).empty());
	fs::remove_all(root);
}

// A memory that flips a bit of the files named here, each time or only the first.
static std::vector<std::string> failing;
static bool fails_once;

static std::string read_failing(const std::string &path, size_t bytes_max)
{
	std::string text = load_file(path, bytes_max);
	const auto found = std::find(failing.begin(), failing.end(), fs::path(path).stem().string());
	if (found != failing.end() && !text.empty()) {
		text[text.size() / 2] ^= 0x10;
		if (fails_once)
			failing.erase(found);
	}
	return text;
}

static size_t count_files(const fs::path &folder)
{
	return static_cast<size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator()));
}

// A sector as a drive answers it, its sum included.
static std::string smart_sector(std::initializer_list<std::array<uint8_t, 12>> entries)
{
	std::string sector(SMART_BYTES, '\0');
	sector[0] = 10;
	size_t at = 2;
	for (const auto &entry : entries) {
		std::copy(entry.begin(), entry.end(), sector.begin() + static_cast<std::ptrdiff_t>(at));
		at += entry.size();
	}
	unsigned sum = 0;
	for (const char c : sector)
		sum += static_cast<uint8_t>(c);
	sector.back() = static_cast<char>(-static_cast<int>(sum & 0xFF));
	return sector;
}

static void test_drive_health()
{
	std::string identity(SMART_BYTES, '\0');
	const std::string model = std::string("ST9320325AS") + std::string(29, ' ');
	for (size_t i = 0; i < model.size(); i++)
		identity[54 + (i ^ 1)] = model[i];
	identity[164] = identity[170] = 1;
	CHECK(parse_identity(identity) == "ST9320325AS");
	identity[170] = 0;
	CHECK(!parse_identity(identity) && !parse_identity("") && !parse_identity(std::string(SMART_BYTES, '\0')));

	// An ID, its flags, its value, the worst, and the six bytes of its count.
	const auto data = [](uint8_t moved, uint8_t pending, uint8_t value = 100) {
		return smart_sector({ { 5, 0x33, 0, value, value, moved }, { 9, 0x32, 0, 73, 73, 0x4E, 0x5E }, { 194, 0x22, 0, 44, 52, 44, 0, 0, 0, 9 }, { 197, 0x12, 0, 100, 100, pending }, { 198, 0x10, 0, 100, 100, pending } });
	};
	const std::string limits = smart_sector({ { 5, 36 }, { 9, 0 }, { 194, 0 }, { 197, 0 }, { 198, 0 } });
	const auto good = parse_health(data(0, 0), limits, false);
	CHECK(good && good->state == DriveHealth::Good && good->hours == 24142 && good->degrees == 44);
	const auto worn = parse_health(data(12, 3), limits, false);
	CHECK(worn && worn->state == DriveHealth::Worn && worn->moved_sectors == 12 && worn->unreadable_sectors == 3);
	// As the drive says, or as its count gets to the maker's limit.
	CHECK(parse_health(data(0, 0), limits, true)->state == DriveHealth::Failing);
	CHECK(parse_health(data(200, 0, 36), limits, false)->state == DriveHealth::Failing && parse_health(data(200, 0, 37), limits, false)->state == DriveHealth::Worn);
	CHECK(parse_health(data(0, 0, 36), "", false)->state == DriveHealth::Good);
	std::string damaged = data(0, 0);
	damaged[7] ^= 1;
	CHECK(!parse_health(damaged, limits, false) && !parse_health("", "", false) && !parse_health(std::string(SMART_BYTES, '\0'), "", false));
}

// A server in memory, as xtreme360_server.py is for the saves, which can go wrong in every way.
struct SavesServer {
	std::map<std::string, std::string> files;
	std::vector<std::pair<std::string, std::string>> versions; // of one game, the newest first: when, and what it was told
	int answers = 0, pushes = 0;
	bool damages = false;
	std::string cut; // a path that's only half sent

	HttpAnswer fetch(const Get &) const
	{
		if (answers)
			return { answers, "" };
		std::string list = R"({"titles":[{"title":"545408A7","versions":[)";
		for (const auto &[when, told] : versions)
			list += (list.ends_with('[') ? "" : ",") + std::string(R"({"when":")") + when + "\"," + told.substr(1);
		return { 200, versions.empty() ? R"({"titles":[]})" : list + "]}]}" };
	}
	HttpAnswer push(const Send &send)
	{
		std::string body(send.bytes, '\0');
		size_t at = 0;
		while (const size_t got = send.give(body.data() + at, std::min<size_t>(body.size() - at, 1000)))
			at += got;
		body.resize(at);
		pushes++;
		if (answers)
			return { answers, "" };
		if (!send.post) {
			files[send.url.substr(send.url.rfind('/') + 1)] = body;
			return { 201, R"({"sha256":")" + sha256(damages ? body + "x" : body) + "\"}" };
		}
		const std::string when = "20270102-01200" + std::to_string(versions.size());
		for (const auto &[name, data] : std::map(files)) {
			if (!name.contains('@'))
				files[when + "@" + name] = data, files.erase(name);
		}
		versions.insert(versions.begin(), { when, body });
		return { 201, "{}" };
	}
	StreamEnd pull(const Stream &stream) const
	{
		const size_t name = stream.url.rfind('/'), when = stream.url.rfind('/', name - 1);
		const auto found = files.find(stream.url.substr(when + 1, name - when - 1) + "@" + stream.url.substr(name + 1));
		if (answers || found == files.end())
			return { answers ? answers : 404, false };
		const bool half = cut == stream.url.substr(name + 1);
		std::string data = half ? found->second.substr(0, found->second.size() / 2) : found->second;
		if (damages && !data.empty())
			data[0] ^= 1;
		return { 200, stream.take(data) && !half };
	}
};

static void test_save_backup()
{
	CHECK(time_of_version("20270102-012000") == 1798852800 && time_of_version("19700101-000000") == 0 && time_of_version("20240229-235959") == 1709251199);
	for (const char *const wrong : { "", "20270102", "2027010a-012000", "20271302-012000", "20270102-250000", "20270102-0120000" })
		CHECK(time_of_version(wrong) == 0);
	// What could leave its folder, or isn't told whole, is left out.
	const std::string sum(64, 'a');
	const auto list = [&](const std::string &name, const std::string &bytes = "1") {
		return parse_saves(R"({"titles":[{"title":"545408A7","versions":[{"when":"20270102-012000","mark":"","files":[{"name":")" + name + R"(","bytes":)" + bytes + R"(,"sha256":")" + sum + "\"}]}]}]}");
	};
	CHECK(list("SGTA50000")->size() == 1 && list("SGTA50000")->at(0x545408A7)[0].bytes() == 1);
	for (const char *const wrong : { "../x", "a/b", "a\\\\b", "..", "" })
		CHECK(list(wrong)->empty());
	CHECK(list("a", "-1")->empty() && list("a", "1e15")->empty() && list("a", "\"1\"")->empty() && !parse_saves("[]") && !parse_saves("") && !parse_saves(R"({"titles":5})"));

	const fs::path root = fs::temp_directory_path() / "xtreme360-saves", game = root / "Content/E000000000000001/545408A7/00000001";
	fs::remove_all(root);
	fs::create_directories(game);
	fs::create_directories(root / "Content/E000000000000001/FFFE07D1/00010000");
	const auto write = [&](const char *name, const std::string &text) { std::ofstream(game / name, std::ios::binary) << text; };
	const auto read = [&](const fs::path &path) {
		std::ifstream file(path, std::ios::binary);
		return std::string(std::istreambuf_iterator(file), {});
	};
	const std::string first(200'000, '1'), second(150'000, '2');
	write("SGTA50000", first);
	write("PGTA50000", "small");
	SavesServer server;
	// What's on another drive has a history of its own.
	SavesServer others;
	const auto of = [&](const std::string &url) -> SavesServer & { return url.contains("/00000000000000BB/") ? others : server; };
	SaveBackup saves({ [&](const Get &get) { return of(get.url).fetch(get); }, [&](const Stream &stream) { return of(stream.url).pull(stream); }, [&](const Send &send) { return of(send.url).push(send); } });
	SaveOwner owner = { "http://here/", { { root.string() + "/", "00000000000000AA" } }, 0xE000000000000001 };
	const auto wait = [&](uint32_t before) {
		for (int i = 0; i < 2000 && (saves.changes() == before || saves.status().state == SaveBackupStatus::Copying || saves.status().state == SaveBackupStatus::Restoring); i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		return saves.status();
	};
	const auto copy = [&] {
		const uint32_t before = saves.changes();
		saves.back_up(owner);
		return wait(before);
	};
	const auto restore = [&](const std::string &when, const std::string &place = "00000000000000AA") {
		const uint32_t before = saves.changes();
		saves.restore(owner, 0x545408A7, when, place);
		return wait(before);
	};
	SaveBackupStatus status = copy();
	CHECK(status.state == SaveBackupStatus::Copied && status.sent == 1 && status.games->at(0x545408A7)[0].bytes() == first.size() + 5);
	// What hasn't changed isn't sent again, and what has is.
	const int pushes = server.pushes;
	CHECK(copy().sent == 0 && server.pushes == pushes);
	write("SGTA50000", second);
	status = copy();
	CHECK(status.sent == 1 && status.games->at(0x545408A7).size() == 2);
	const std::string oldest = status.games->at(0x545408A7)[1].when;

	// Whatever goes wrong, the console's own stay as they are.
	const auto untouched = [&] { return read(game / "SGTA50000") == second && read(game / "PGTA50000") == "small"; };
	server.damages = true;
	CHECK(restore(oldest).problem == SaveBackupStatus::Damaged && untouched());
	server.damages = false;
	server.cut = "SGTA50000";
	CHECK(restore(oldest).problem == SaveBackupStatus::Network && untouched());
	server.cut.clear();
	CHECK(restore("20200101-000000").state == SaveBackupStatus::Failed && untouched());
	server.answers = 401;
	CHECK(restore(oldest).problem == SaveBackupStatus::Refused && untouched() && copy().problem == SaveBackupStatus::Refused);
	server.answers = 0;

	status = restore(oldest);
	CHECK(status.state == SaveBackupStatus::Restored && read(game / "SGTA50000") == first && read(game / "PGTA50000") == "small");
	CHECK(read(root / "Xtreme360/saves/before-E000000000000001-545408A7/SGTA50000") == second && !fs::exists(root / "Xtreme360/saves/coming"));
	// With nothing left on the console it comes back too.
	fs::remove_all(root / "Content/E000000000000001/545408A7");
	CHECK(restore(oldest).state == SaveBackupStatus::Restored && read(game / "SGTA50000") == first);
	CHECK(!saves.busy());

	// The same game on a USB drive: each goes back to where it was, and neither touches the other.
	const fs::path usb = root / "usb", other = usb / "Content/E000000000000001/545408A7/00000001";
	fs::create_directories(other);
	std::ofstream(other / "SGTA50000") << "on the other";
	owner.places.push_back({ usb.string() + "/", "00000000000000BB" });
	status = copy();
	CHECK(status.state == SaveBackupStatus::Copied && others.versions.size() == 1 && !others.versions.empty());
	const auto &both = status.games->at(0x545408A7);
	const auto there = std::find_if(both.begin(), both.end(), [](const SaveVersion &one) { return one.place == "00000000000000BB"; });
	CHECK(there != both.end() && there->root == usb.string() + "/" && both.size() == server.versions.size() + 1);
	CHECK(copy().sent == 0);
	std::ofstream(other / "SGTA50000") << "changed";
	CHECK(restore("20270102-012000", "00000000000000BB").state == SaveBackupStatus::Restored && read(other / "SGTA50000") == "on the other" && read(game / "SGTA50000") == first);
	CHECK(read(usb / "Xtreme360/saves/before-E000000000000001-545408A7/SGTA50000") == "changed");
	// Taken out, it has nowhere to go back to.
	owner.places.pop_back();
	CHECK(restore("20270102-012000", "00000000000000BB").problem == SaveBackupStatus::Disk && read(game / "SGTA50000") == first);

	// What doesn't get there as it left is told.
	write("SGTA50000", second + "3");
	server.damages = true;
	CHECK(copy().problem == SaveBackupStatus::Damaged);
	server.damages = false;
	server.answers = 507;
	CHECK(copy().problem == SaveBackupStatus::NoSpace);
}

static void test_bad_memory()
{
	const fs::path root = fs::temp_directory_path() / "xtreme360-memory";
	fs::remove_all(root);
	fs::create_directories(root);
	const std::string path = (root / "a.json").string();

	// Every read is wrong: the old file stays, and what was tried keeps its blocks.
	CHECK(save_file(path, "old").saved);
	failing = { "a.json" };
	SaveResult saved = save_file(path, "new", read_failing);
	CHECK(!saved && saved.damaged && load_file(path, 10) == "old" && count_files(root) == 4);
	// Only the first is.
	fails_once = true;
	saved = save_file(path, "new", read_failing);
	CHECK(saved && saved.damaged && load_file(path, 10) == "new" && count_files(root) == 5);
	saved = save_file(path, "newer", read_failing);
	CHECK(saved && !saved.damaged && load_file(path, 10) == "newer");
	for (int i = 0; i < 40; i++) {
		failing = { "a.json" };
		CHECK(save_file(path, std::to_string(i), read_failing).saved);
	}
	CHECK(load_file(path, 10) == "39" && count_files(root) == 17);

	constexpr uint64_t SIZE = 4 * 1024 * 1024;
	const std::string folder = (root / "check").string();
	StorageCheck check = check_storage(folder, SIZE);
	CHECK(check.complete && check.bytes == SIZE && check.bad_files == 0 && !has_bad_storage(folder) && !fs::exists(folder));

	// One read wrong and the next right isn't a bad memory.
	failing = { "3", "7" };
	check = check_storage(folder, SIZE, nullptr, read_failing);
	CHECK(check.complete && check.bad_files == 0 && failing.empty());

	fails_once = false;
	failing = { "3", "7" };
	check = check_storage(folder, SIZE, nullptr, read_failing);
	CHECK(check.complete && check.bad_files == 2 && has_bad_storage(folder) && count_files(folder) == 2);
	// They stay while they read wrong, a leftover goes, and new files take other names.
	write(folder + "/99.new", Buffer(10));
	check = check_storage(folder, SIZE, nullptr, read_failing);
	CHECK(check.complete && check.bad_files == 2 && count_files(folder) == 2 && fs::exists(folder + "/7.bad"));
	failing = { "3" };
	CHECK(check_storage(folder, 0, nullptr, read_failing).bad_files == 1 && has_bad_storage(folder));
	failing = {};
	CHECK(check_storage(folder, 0).bad_files == 0 && !has_bad_storage(folder));

	CHECK(!check_storage((root / "missing" / "check").string(), SIZE).complete);
	CHECK(!check_storage(path, SIZE).complete && !has_bad_storage(path));
	{
		StorageChecker checker(folder, uint64_t{ 1 } << 40);
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		CHECK(!checker.result());
	}
	CHECK(!fs::exists(folder)); // stopped halfway, it leaves nothing
	StorageChecker checker(folder, SIZE);
	for (int i = 0; i < 2000 && !checker.result(); i++)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	CHECK(checker.result() && checker.result()->complete);
	fs::remove_all(root);
}

static void test_half()
{
	// A clear pixel takes from the alpha and not from the color.
	const Image half = half_of({ 4, 2, { 0xFF102030, 0xFF102030, 0xFF000000, 0xFFFFFFFF, 0, 0xFF102030, 0xFF000000, 0xFFFFFFFF } });
	CHECK(half.width == 2 && half.height == 1 && half.pixels == std::vector<uint32_t>({ 0xBF102030, 0xFF808080 }));
	CHECK(half_of({ 2, 2, { 0, 0, 0, 0 } }).pixels == std::vector<uint32_t>({ 0 }));
}

static void test_navigation()
{
	Navigation navigation;
	PadState pad;
	pad.left_y = -20000;
	CHECK(navigation.update(pad, 1000) == BUTTON_DOWN && navigation.update(pad, 1016) == 0);
	pad.left_y = -12000; // still past where it lets go
	CHECK(navigation.update(pad, 1300) == 0 && navigation.update(pad, 1380) == BUTTON_DOWN && navigation.update(pad, 1400) == 0);
	int count = 0;
	for (uint32_t time = 1400; time < 3400; time += 16)
		count += navigation.update(pad, time) == BUTTON_DOWN;
	CHECK(count > 20 && count < 40);
	pad.left_y = -9000;
	CHECK(navigation.update(pad, 3400) == 0);
	pad.left_y = -12000; // not far enough to count anew
	CHECK(navigation.update(pad, 3500) == 0);
	pad = {};
	pad.right_x = 32767;
	pad.right_y = 20000;
	CHECK(navigation.update(pad, 3600) == BUTTON_RIGHT);
	pad.right_x = -32768;
	CHECK(navigation.update(pad, 3616) == BUTTON_LEFT);
	pad = {};
	pad.buttons = 0x1000 | BUTTON_UP;
	CHECK(navigation.update(pad, 0xFFFFFFF0u) == pad.buttons && navigation.update(pad, 0x20) == 0);
	CHECK(navigation.update(pad, 0x200) == BUTTON_UP); // only directions repeat, and the clock may start over

	// B at once, and where it closes something only after a while, once, and not if it's let go before.
	const PadState b = { .buttons = BUTTON_B };
	CHECK(navigation.update({}, 1000) == 0 && navigation.update(b, 1010) == BUTTON_B && navigation.update(b, 2000) == 0 && navigation.update({}, 2010) == 0);
	CHECK(!navigation.let_go() && navigation.update(b, 3000, true) == 0 && navigation.holding() == 0);
	CHECK(navigation.update(b, 3200, true) == 0 && navigation.holding() == 0.5f && navigation.update(b, 3400, true) == BUTTON_B && navigation.holding() == 0);
	CHECK(navigation.update(b, 4000, true) == 0 && navigation.update({}, 4010, true) == 0 && !navigation.let_go());
	CHECK(navigation.update(b, 5000, true) == 0 && navigation.update({}, 5100, true) == 0 && navigation.let_go() && navigation.holding() == 0);
	CHECK(navigation.update({}, 5110, true) == 0 && !navigation.let_go());
	// Held since something it didn't have to be held for, it does nothing more.
	CHECK(navigation.update(b, 6000) == BUTTON_B && navigation.update(b, 6500, true) == 0 && navigation.update({}, 6600, true) == 0 && !navigation.let_go());
}

static void test_ftp_account()
{
	const auto account = parse_ftp_account(write_ftp_account({ "xtreme", "12345678\"é" }));
	CHECK(account && account->user == "xtreme" && account->password == "12345678\"é");
	for (const char *const text : { "", "{}", R"({"user":"xtreme"})", R"({"user":"xtreme","password":""})",
			 R"({"user":"xtreme","password":"12345"})", R"({"user":"","password":"12345678"})",
			 R"({"user":"xtreme","password":12345678})", R"({"user":"a\nb","password":"12345678"})" })
		CHECK(!parse_ftp_account(text));
}

static void test_settings()
{
	Settings settings;
	settings.layout = Layout::List;
	settings.show_names = false;
	settings.home_side = HomeSide::MostPlayed;
	settings.apps_list = true;
	settings.apps_sort = SortOrder::LastPlayed;
	settings.files_by_folder = settings.files_by_name = settings.system_partitions = settings.ftp = true;
	settings.check_updates = settings.set_clock = false;
	settings.assistants = true;
	settings.auto_update = settings.by_platform = settings.hide_private = true;
	settings.time_zone = -180;
	settings.sounds = SoundStyle::Tactile;
	settings.fan = 70;
	settings.bad_sectors = 12;
	settings.save_backup = true;
	settings.large_text = settings.high_contrast = settings.less_motion = settings.safe_colors = settings.kids = true;
	settings.kids_pin = lock_pin("0361");
	settings.plugins_on = { "browser", "emulators" };
	settings.language = "pt-BR";
	CHECK(parse_settings(write_settings(settings)) == settings && parse_settings(write_settings({})) == Settings());
	CHECK(parse_settings("{") == Settings() && parse_settings(R"({"ftp":1,"language":5,"games":[],"apps":7})") == Settings());
	// Without a PIN that can be typed there would be no way out.
	CHECK(!parse_settings(R"({"kids":true})").kids && !parse_settings(R"({"kids":true,"kids_pin":"1234"})").kids);
	CHECK(opens("0361", settings.kids_pin) && !opens("0362", settings.kids_pin) && !opens("", settings.kids_pin) && !opens("1234", "1234") && lock_pin("0361") != lock_pin("0361"));
}

static void test_fan()
{
	for (const char *const wrong : { "40", "55", "110", "-70", "\"70\"", "true" })
		CHECK(parse_settings(std::string(R"({"fan":)") + wrong + "}").fan == 0);
	bool resting = false;
	CHECK(fan_for(0, 95, resting) == 0 && !resting);
	CHECK(fan_for(50, 79, resting) == 50 && !resting && fan_for(50, 81, resting) == 0 && resting);
	// Not back at once, or it would come and go.
	CHECK(fan_for(50, 75, resting) == 0 && resting && fan_for(50, 69, resting) == 50 && !resting);
}

static void test_sounds()
{
	SoundMixer mixer;
	std::array<float, 256> left, right;
	const auto silence = [](const auto &samples) { return std::all_of(samples.begin(), samples.end(), [](float one) { return one == 0; }); };
	mixer.start(Sound::Choose, SoundStyle::Off);
	mixer.start(Sound::None, SoundStyle::Soft);
	(void)mixer.fill(left, right);
	CHECK(silence(left) && silence(right));
	for (const SoundStyle style : { SoundStyle::Soft, SoundStyle::Tactile, SoundStyle::Deep }) {
		for (const Sound sound : { Sound::Move, Sound::Tab, Sound::Choose, Sound::Back }) {
			while (mixer.fill(left, right)) {
			}
			mixer.start(sound, style);
			float most = 0, before = 0, jump = 0;
			int frames = 0;
			for (; mixer.fill(left, right) && frames < 1000; frames++) {
				for (size_t i = 0; i < left.size(); i++) {
					most = std::max({ most, std::fabs(left[i]), std::fabs(right[i]) });
					jump = std::max(jump, std::fabs(left[i] - before));
					before = left[i];
				}
			}
			// It's heard, it's over soon, and it has no click.
			CHECK(most > 0.015f && most < 0.15f && frames * 256 < 2 * SoundMixer::RATE && jump < 0.04f && std::fabs(before) < 0.001f);
		}
	}
	// Holding a direction makes it fainter, and letting go brings it back.
	const auto loudest = [&](int fills) {
		float most = 0;
		for (int i = 0; i < fills; i++) {
			(void)mixer.fill(left, right);
			most = std::max(most, std::fabs(*std::max_element(left.begin(), left.end())));
		}
		return most;
	};
	(void)loudest(400);
	mixer.start(Sound::Move, SoundStyle::Deep);
	const float first = loudest(20);
	for (int i = 0; i < 10; i++) {
		mixer.start(Sound::Move, SoundStyle::Deep);
		(void)loudest(20);
	}
	mixer.start(Sound::Move, SoundStyle::Deep);
	CHECK(loudest(20) < first * 0.6f);
	(void)loudest(100);
	mixer.start(Sound::Move, SoundStyle::Deep);
	CHECK(loudest(20) > first * 0.75f);
	for (int i = 0; i < 300; i++) {
		mixer.start(Sound::Choose, SoundStyle::Deep);
		(void)mixer.fill(left, right);
		CHECK(std::all_of(left.begin(), left.end(), [](float one) { return std::fabs(one) < 1; }));
	}
}

static void test_events()
{
	CHECK(without_addresses("ftp://a:b@192.168.0.5/x and 10.1.2.3:8360, or 10.1.2.3") == "(address) and (address), or (address)");
	CHECK(without_addresses("Xtreme360 0.0.5, kernel 17559, 045E:0000, 1.2.3, 1234.5.6.7\nx") == "Xtreme360 0.0.5, kernel 17559, 045E:0000, 1.2.3, 1234.5.6.7 x");
	CHECK(without_addresses("").empty() && without_addresses("1.2.3.") == "1.2.3." && without_addresses("1.2.3.4") == "(address)");

	const std::string path = (fs::temp_directory_path() / "xtreme360-events.txt").string();
	fs::remove(path);
	const auto text = [&] { return load_file(path, 1 << 20); };
	{
		EventLog log(path);
		log.begin("Xtreme360 0.0.5");
		CHECK(text().starts_with("Xtreme360's events") && text().contains(" START Xtreme360 0.0.5\n") && !text().contains("goodbye"));
		log.add("Turning off the plug-in controllers");
	}
	{
		// It's kept, and what came last before it stopped is told.
		EventLog log(path);
		log.begin("again");
		CHECK(text().contains("no goodbye") && text().contains(": Turning off the plug-in controllers\n") && text().ends_with("controllers\n"));
		log.end("Opening Tobu Tobu Girl");
	}
	{
		EventLog log(path);
		const size_t before = text().size();
		log.begin("third");
		CHECK(text().substr(before).contains("START third") && !text().substr(before).contains("goodbye"));
		// It never grows past its most, and keeps whole lines, the newest.
		for (int i = 0; i < 3000; i++)
			log.add("line " + std::to_string(i) + " at 192.168.0.5");
		const std::string now = text();
		CHECK(now.size() <= EventLog::BYTES_MAX && now.size() > EventLog::BYTES_MAX / 3 && now.starts_with("Xtreme360's events") && now.ends_with("line 2999 at (address)\n"));
		CHECK(now.substr(now.find("\n\n") + 2).starts_with("20") && !now.contains("192.168"));
	}
	{
		// What's older than two days goes, but what came last is still told.
		const auto line = [](int hours, const char *what) {
			const time_t then = time(nullptr) - hours * 3600;
			char start[32];
			strftime(start, sizeof start, "%Y-%m-%d %H:%M:%S       ", localtime(&then));
			return start + std::string(what) + "\n";
		};
		std::ofstream(path) << line(80, "three days ago") << line(49, "two days and an hour ago") << line(40, "yesterday") << "2005-11-22 00:00:10       without a date\n" << line(3, "today");
		EventLog(path).begin("x");
		CHECK(!text().contains("days") && text().contains("yesterday") && text().contains("without a date") && text().contains("controllers") == false && text().contains(": today\n"));
		std::ofstream(path) << line(80, "three days ago");
		EventLog(path).begin("x");
		const std::string left = text();
		CHECK(left.contains(": three days ago\n") && std::count(left.begin(), left.end(), '\n') == 5);
	}
	fs::remove(path);
}

static void test_search()
{
	SearchIndex index;
	for (const auto &[name, tags] : { std::pair{ "Órbita 9", "jogo xbla" }, { "Nome dos jogos", "opcao" }, { "Bosque: Edição", "jogo" },
			 { "Controles", "gamesir manete" }, { "Rede e FTP", "wi-fi" } })
		index.add(name, tags);
	using Found = std::vector<size_t>;
	CHECK((index.find("orb") == Found{ 0 }) && (index.find("ÓRBITA") == Found{ 0 }) && (index.find("edi") == Found{ 2 }));
	CHECK((index.find("jogo") == Found{ 1, 0, 2 }) && (index.find("j x") == Found{ 0 }) && (index.find("gamesir") == Found{ 3 }));
	CHECK((index.find("ftp") == Found{ 4 }) && (index.find("fi") == Found{ 4 }) && index.find("bita").empty());
	CHECK(index.find("").empty() && index.find("  ").empty() && (index.find(" orb  9") == Found{ 0 }));
	CHECK(index.leads("or", 'b') && !index.leads("or", 'x') && index.leads("orbita", ' ') && index.leads("", 'n'));
}

static FileProgress run_job(FileJob job)
{
	const FileRunner runner(std::move(job));
	while (!runner.progress().finished)
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	return runner.progress();
}

// The drives are folders with a drive's name, so that the paths look as they do on the console.
static void test_files()
{
	const fs::path root = fs::temp_directory_path() / "xtreme360-files", before = fs::current_path();
	fs::remove_all(root);
	fs::create_directories(root / "hdd:");
	fs::current_path(root);
	Buffer large(5 * 1024 * 1024 + 7);
	for (size_t i = 0; i < large.size(); i++)
		large[i] = static_cast<uint8_t>(i * 31 + (i >> 11));
	write("usb0:/My things/Rally/default.xex", make_xex(3));
	write("usb0:/My things/Rally/data/tracks.bin", large);
	write("usb0:/My things/film.mkv", Buffer(9));
	write("usb0:/Content/0000000000000000/00000001/00007000/ABCD", make_package(0x7000, 1, u"alpha"));
	write("usb0:/Content/0000000000000000/00000001/00007000/ABCD.data/Data0000", large);
	write("usb0:/loose/EF01", make_package(0xD0000, 2, {}));
	write("usb0:/loose/UPDATE", make_package(0xB0000, 2, u"Update"));

	const auto found = find_games("usb0:/");
	CHECK(found.size() == 3 && find_games("usb1:/").empty());
	const auto named = [&](std::string_view name) {
		const auto game = std::find_if(found.begin(), found.end(), [&](const Game &g) { return g.name == name; });
		CHECK(game != found.end());
		return game != found.end() ? *game : Game();
	};
	const Game rally = named("Rally"), alpha = named("alpha"), arcade = named("EF01");
	CHECK(rally.size_bytes > large.size() && rally.path == "usb0:/My things/Rally/default.xex");

	// With what it installed, but not a game that's there itself; a package's size is added to, not its folder's.
	write("usb0:/Content/0000000000000000/00000003/00000002/DISC", Buffer(50));
	write("usb0:/Content/0000000000000000/00000003/00007000/GAME", Buffer(700));
	write("usb0:/Content/0000000000000000/00000003/00000001/SAVE", Buffer(30));
	write("usb0:/Content/0000000000000000/00000001/000B0000/UPDATE", Buffer(5));
	CHECK(game_bytes(rally, false) == rally.size_bytes && game_bytes(rally, true) == rally.size_bytes + 50);
	CHECK(game_bytes(alpha, false) == alpha.size_bytes && game_bytes(alpha, true) == alpha.size_bytes + 5);
	CHECK(game_bytes({ .title_id = 3, .name = "Gone", .path = "usb0:/gone/default.xex" }, true) == 0);
	CHECK(installed_folders(rally) == std::vector<std::string>{ "usb0:/Content/0000000000000000/00000003/00000002" });
	CHECK(installed_folders({ .title_id = 3, .name = "App", .path = "usb0:/Apps/App/default.xex" }).empty());
	CHECK(installed_folders({ .title_id = 0, .name = "None", .path = "usb0:/None/default.xex" }).empty());
	CHECK(run_job({ FileAction::Delete, { { installed_folders(rally)[0], "" } } }).error == FileError::None && installed_folders(rally).empty()
		&& fs::exists("usb0:/Content/0000000000000000/00000003/00000001/SAVE") && fs::exists("usb0:/Content/0000000000000000/00000003/00007000/GAME"));
	fs::remove_all("usb0:/Content/0000000000000000/00000003");
	fs::remove_all("usb0:/Content/0000000000000000/00000001/000B0000");

	FileJob copy;
	for (const Game &game : { rally, alpha, arcade }) {
		for (const FileItem &item : game_items(game, "hdd:/", false))
			copy.items.push_back(item);
	}
	copy.verify = true;
	const FileProgress copied = run_job(copy);
	CHECK(copied.error == FileError::None && copied.done == copied.total && copied.total > 2 * large.size());
	CHECK(read_file("hdd:/Games/Rally/data/tracks.bin") == large && !fs::exists("hdd:/Games/.xtpart"));
	CHECK(read_file("hdd:/Content/0000000000000000/00000001/00007000/ABCD.data/Data0000") == large);
	CHECK(scan_library({ { "hdd:/Games" }, { "hdd:/Content/0000000000000000" } }).size() == 3);
	CHECK(run_job(copy).error == FileError::Exists);
	CHECK(game_items(rally, "hdd:/", true)[0].to == "hdd:/Apps/Rally");

	CHECK(run_job({ FileAction::MakeFolder, { { "", "hdd:/New" } } }).error == FileError::None && fs::is_directory("hdd:/New"));
	CHECK(run_job({ FileAction::Rename, { { "hdd:/New", "hdd:/Old" } } }).error == FileError::None && fs::is_directory("hdd:/Old"));
	CHECK(run_job({ FileAction::Move, { { "hdd:/Games/Rally", "usb0:/Rally" } } }).error == FileError::None);
	CHECK(!fs::exists("hdd:/Games/Rally") && read_file("usb0:/Rally/data/tracks.bin") == large);
	{
		// Of a game in two parts, the second can't be read: the first stays too, and nothing of it is left on the other drive.
		const std::vector<Game> here = scan_library({ {}, { "hdd:/Content/0000000000000000" } });
		const auto packed = std::find_if(here.begin(), here.end(), [](const Game &game) { return game.path.ends_with("ABCD"); });
		CHECK(packed != here.end());
		const std::vector<FileItem> items = items_to_drive(*packed, "usb1:/");
		CHECK(items.size() == 2 && items[1].from == packed->path && items[1].to == "usb1:/" + packed->path.substr(5) && items[0].to == items[1].to + ".data");
		fs::create_directories("usb1:/");
		fs::permissions(packed->path, fs::perms::none);
		if (geteuid() != 0) {
			CHECK(run_job({ FileAction::Move, items, true }).error == FileError::Read);
			CHECK(fs::exists(packed->path) && read_file(packed->path + ".data/Data0000") == large && !fs::exists(items[0].to) && !fs::exists(items[1].to));
		}
		fs::permissions(packed->path, fs::perms::owner_all);
		// And whole when all goes well.
		CHECK(run_job({ FileAction::Move, items, true }).error == FileError::None && !fs::exists(packed->path) && !fs::exists(packed->path + ".data"));
		CHECK(scan_library({ {}, { "usb1:/Content/0000000000000000" } }).size() == 1 && read_file(items[0].to + "/Data0000") == large);
		for (FileItem back : items)
			CHECK(run_job({ FileAction::Move, { { back.to, back.from } } }).error == FileError::None);
		const Game inside = { .name = "City", .path = "hdd:/Games/Cities/City/default.xex" };
		CHECK(items_to_drive(inside, "usb1:/")[0].to == "usb1:/Games/Cities/City");
	}
	CHECK(run_job({ FileAction::Copy, { { "usb0:/Rally", "usb0:/Rally/in/itself" } } }).error == FileError::Exists);
	CHECK(run_job({ FileAction::Copy, { { "usb0:/none", "hdd:/none" } } }).error == FileError::Read);
	CHECK(run_job({ FileAction::Delete, game_files(alpha) }).error == FileError::None && find_games("usb0:/").size() == 3);

	write("hdd:/Content/E0000A/profile", Buffer(3));
	for (const char *const path : { "hdd:/", "hdd:", "hdd:/Content", "hdd:/content/E0000A/profile", "hdd:/Content/0000000000000000",
			 "hdd:/Xtreme360/default.xex", "hdd:/App", "hdd:/launch.ini", "xtmu:/Xtreme360", "xtflash:/dash.xex", "hdd:/Games/../Content", "" }) {
		CHECK(is_protected(path));
		CHECK(run_job({ FileAction::Delete, { { path, "" } } }).error == FileError::Protected);
	}
	CHECK(fs::exists("hdd:/Content/E0000A/profile"));
	for (const char *const path : { "hdd:/Games", "hdd:/Content/0000000000000000/584108A9", "usb0:/Content", "hdd:/Apps/Xtreme360" })
		CHECK(!is_protected(path));
	CHECK(is_file_name("Rally 2") && !is_file_name("") && !is_file_name("..") && !is_file_name("a/b") && !is_file_name(std::string(43, 'a')));

	const auto entries = list_entries("usb0:/My things");
	CHECK(entries.size() == 2 && entries[0].name == "Rally" && entries[0].folder && entries[1].bytes == 9);
	{
		// Let go of halfway: nothing's left of it.
		FileRunner runner({ FileAction::Copy, { { "usb0:/Rally", "hdd:/Games/Cut" } } });
		runner.cancel();
	}
	CHECK(!fs::exists("hdd:/Games/.xtpart"));
	fs::current_path(before);
	fs::remove_all(root);
}

// How far a block's colors are from the pixels it stands for, at worst.
int worst_color(const Image &image, const std::vector<uint16_t> &blocks)
{
	int worst = 0;
	for (int y = 0; y < image.height; y++) {
		for (int x = 0; x < image.width; x++) {
			const uint16_t *const block = &blocks[static_cast<size_t>(y / 4 * (image.width / 4) + x / 4) * 4];
			const int which = (block[2 + y % 4 / 2] >> (2 * (y % 2 * 4 + x % 4))) & 3;
			const uint32_t pixel = image.pixels[static_cast<size_t>(y * image.width + x)];
			for (const auto &[shift, bits, at] : { std::array{ 11, 5, 16 }, std::array{ 5, 6, 8 }, std::array{ 0, 5, 0 } }) {
				const int most = (1 << bits) - 1, a = (block[0] >> shift & most) * 255 / most, b = (block[1] >> shift & most) * 255 / most;
				const int value = which == 0 ? a : which == 1 ? b : which == 2 ? (2 * a + b) / 3 : (a + 2 * b) / 3;
				worst = std::max(worst, std::abs(value - static_cast<int>(pixel >> at & 255)));
			}
		}
	}
	return worst;
}

void test_cover(const std::string &png)
{
	Image shades = { 64, 32, {} };
	for (uint32_t y = 0; y < 32; y++) {
		for (uint32_t x = 0; x < 64; x++)
			shades.pixels.push_back(0xFF000000 | x * 4 << 16 | (x * 2 + y * 2) << 8 | 40);
	}
	const auto levels = compress(shades, 3);
	CHECK(levels.size() == 3 && levels[0].size() == 64 * 32 / 4 && levels[2].size() == 16 * 8 / 4);
	CHECK(worst_color(shades, levels[0]) <= 12);

	// Blurred, one color stays, and two halves meet in the middle with neither's edge left.
	Image halves = { 384, 512, std::vector<uint32_t>(384 * 512, 0xFF204060) };
	const Image even = blurred(compress(halves, 5), Art::Cover);
	CHECK(even.width == 64 && even.height == 36 && std::all_of(even.pixels.begin(), even.pixels.end(), [&](uint32_t one) { return one == even.pixels[0]; }));
	CHECK(std::abs(static_cast<int>(even.pixels[0] >> 8 & 255) - 0x40) < 8);
	for (size_t i = 0; i < halves.pixels.size(); i++)
		halves.pixels[i] = i % 384 < 192 ? 0xFF000000 : 0xFFFFFFFF;
	const Image soft = blurred(compress(halves, 5), Art::Cover);
	const auto green = [&](size_t x) { return static_cast<int>(soft.pixels[18 * 64 + x] >> 8 & 255); };
	CHECK(green(0) < 4 && green(63) > 251 && green(31) > 80 && green(32) < 176 && green(34) - green(29) < 200);
	CHECK(blurred({}, Art::Cover).pixels.empty() && blurred(compress(halves, 5), Art::Wide).pixels.empty());

	const std::string file = load_file(png, 1 << 20);
	const Bytes bytes(reinterpret_cast<const uint8_t *>(file.data()), file.size());
	const auto cover = make_cover(bytes);
	CHECK(cover && cover->width == 384 && cover->pixels.size() == 384 * 512);
	CHECK(!make_cover({}) && !make_cover(bytes.first(20)));
	for (size_t i = 0; i < 400; i++) {
		std::vector<uint8_t> broken(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(bytes.size() * (i % 7 + 1) / 7));
		broken[i * 7919 % broken.size()] ^= static_cast<uint8_t>(1 + i);
		(void)make_cover(broken);
	}

	// A whole box: red back, green spine, blue front. Only the front is left.
	const std::string box = load_file((fs::path(png).parent_path() / "box.png").string(), 1 << 20);
	const Bytes box_bytes(reinterpret_cast<const uint8_t *>(box.data()), box.size());
	const auto front = make_cover(box_bytes);
	CHECK(front && std::all_of(front->pixels.begin(), front->pixels.end(), [](uint32_t pixel) { return (pixel & 0xFFFFFF) == 0x2040C0; }));

	const fs::path root = fs::temp_directory_path() / "xtreme360-covers", before = fs::current_path();
	fs::remove_all(root);
	fs::create_directories(root / "covers");
	fs::create_directories(root / "Rally");
	fs::current_path(root);
	Game rally = { .title_id = 0x45410830, .name = "Rally", .path = "Rally/default.xex" };
	const auto load_levels = [&] {
		CoverLoader loader("covers");
		loader.want(rally);
		std::optional<Cover> got;
		while (!(got = loader.take()))
			std::this_thread::yield();
		CHECK(got->path == rally.path);
		return got->levels;
	};
	const auto load = [&] { return load_levels().size(); };
	CHECK(cover_name(rally) == "45410830" && load() == 0);
	std::ofstream("Rally/Shot.PNG", std::ios::binary) << file;
	std::ofstream("Rally/bad.png") << "no";
	const std::vector<std::string> images = list_images({ "covers", "Rally", "none" });
	CHECK(images.size() == 2);
	CHECK(set_cover("covers", rally, "Rally/Shot.PNG") && load() == 5);
	CHECK(!set_cover("covers", rally, "Rally/bad.png") && load() == 5);
	CHECK(set_cover("covers", rally, "") && load() == 0);
	std::ofstream("Rally/cover.png", std::ios::binary) << file;
	CHECK(load() == 5);

	// Made once: the second time it's the ready one that comes, until the image changes or something's wrong with it.
	const std::string ready = "covers/ready/45410830.cover";
	const uint64_t mark = image_mark("Rally/cover.png");
	uint64_t kept = 0;
	const Levels made = load_ready(ready, Art::Cover, kept);
	CHECK(made.size() == 5 && made == compress(*cover, 5) && kept == mark && mark);
	Levels marked = made;
	marked[0][0] = static_cast<uint16_t>(~marked[0][0]);
	CHECK(save_ready(ready, Art::Cover, mark, marked) && load_levels() == marked);
	std::string damaged = load_file(ready, 1 << 20);
	damaged[damaged.size() / 2] = static_cast<char>(~damaged[damaged.size() / 2]);
	for (const std::string &bad : { damaged, damaged.substr(0, 1000), std::string() }) {
		std::ofstream(ready, std::ios::binary) << bad;
		CHECK(load_levels() == made && load_ready(ready, Art::Cover, kept) == made);
	}
	CHECK(save_ready(ready, Art::Cover, mark, marked));
	std::ofstream("Rally/cover.png", std::ios::binary) << box;
	{
		// The one that was ready comes at once, and then the right one.
		CoverLoader loader("covers");
		loader.want(rally);
		std::vector<Levels> got;
		while (got.size() < 2) {
			if (auto cover = loader.take())
				got.push_back(std::move(cover->levels));
			std::this_thread::yield();
		}
		CHECK(got[0] == marked && got[1] == compress(*front, 5));
	}
	CHECK(load_levels() == compress(*front, 5));

	// Ahead of being asked for, and without what's left of games that are gone.
	fs::remove(ready);
	std::ofstream("covers/ready/00000001.cover") << "gone";
	{
		CoverLoader loader("covers");
		loader.prepare_ahead({ rally, { .title_id = 2, .name = "None", .path = "None/default.xex" } });
		for (int i = 0; i < 2000 && !fs::exists(ready); i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		CHECK(!loader.take());
	}
	CHECK(load_ready(ready, Art::Cover, kept) == compress(*front, 5) && kept == image_mark("Rally/cover.png"));
	CHECK(std::distance(fs::directory_iterator("covers/ready"), {}) == 1);
	fs::remove("Rally/cover.png");

	// What an app brings for Aurora: twelve by sixteen, half of it red and half blue.
	const auto aurora = [](size_t place) {
		std::string art(2048 + 4 * 32 * 16, 0);
		const auto put = [&](size_t at, uint32_t value, size_t bytes) {
			for (size_t i = 0; i < bytes; i++)
				art[at + i] = static_cast<char>(value >> 8 * (bytes - 1 - i));
		};
		const size_t at = 20 + place * 64;
		put(0, 0x52584541, 4), put(at + 4, 4 * 32 * 16, 4), put(at + 40, 4 << 22 | 2, 4), put(at + 44, 0x54, 4), put(at + 48, 15 << 13 | 11, 4);
		for (size_t block = 0; block < 4 * 32; block++) {
			put(2048 + block * 16, 0x00FF, 2);
			put(2048 + block * 16 + 8, block / 32 < 2 ? 0xF800 : 0x001F, 2);
		}
		return art;
	};
	const auto art_bytes = [](const std::string &art) { return Bytes(reinterpret_cast<const uint8_t *>(art.data()), art.size()); };
	const std::string art = aurora(AURORA_COVER);
	const auto picture = read_aurora_art(art_bytes(art), AURORA_COVER, 1000);
	CHECK(picture && picture->width == 12 && picture->height == 16 && be32(picture->pixels, 0) == 0xFF0000FF && be32(picture->pixels, 15 * 12 * 4) == 0x0000FFFF);
	CHECK(!read_aurora_art(art_bytes(art), AURORA_COVER, 100) && !read_aurora_art(art_bytes(art), AURORA_BACKGROUND, 1000) && !read_aurora_art(art_bytes(art), 99, 1000));
	const auto from_art = make_cover(art_bytes(art));
	CHECK(from_art && from_art->pixels.front() == 0xFFFF0000 && from_art->pixels.back() == 0xFF0000FF && !make_wide(art_bytes(art)));
	for (size_t i = 0; i < 2000; i++) {
		std::string broken = art.substr(0, art.size() * (i % 5 + 1) / 5);
		broken[20 + AURORA_COVER * 64 + i % 64] ^= static_cast<char>(1 + i / 64 * 7);
		(void)read_aurora_art(art_bytes(broken), AURORA_COVER, 1 << 20);
	}
	fs::create_directories("Rally/aurora-art");
	fs::remove(ready);
	std::ofstream("Rally/aurora-art/GC45410830.asset", std::ios::binary) << art;
	CHECK(load_levels() == compress(*from_art, 5));
	// One of Aurora's empty ones doesn't count, and the covers folder comes first.
	std::ofstream("covers/GC45410830.asset", std::ios::binary) << art.substr(0, 2048);
	CHECK(!image_mark("covers/GC45410830.asset") && load_levels() == compress(*from_art, 5));
	fs::rename("Rally/aurora-art/GC45410830.asset", "covers/GC45410830.asset");
	CHECK(load() == 5 && image_mark("covers/GC45410830.asset"));
	fs::remove("covers/GC45410830.asset");

	// A plug-in's pictures go by the same names as a game's.
	Plugin hello;
	hello.id = "hello";
	const Game face = plugin_face(hello);
	CHECK(face.path == "game:/plugins/hello/plugin.json" && cover_name(face).starts_with("app-"));

	// From the user's address: out of reach, damaged, not there, found, and never asked for again.
	std::vector<std::string> asked;
	std::map<std::string, HttpAnswer> there;
	const auto fetch = [&](const Get &get) {
		asked.push_back(get.url);
		const auto at = there.find(get.url);
		return at == there.end() ? HttpAnswer{ 404, "" } : at->second;
	};
	const auto load_from = [&](const Game &game, const std::vector<std::string> &addresses, Art art, int answers, bool forget = false) {
		asked.clear();
		CoverLoader loader("covers", nullptr, fetch, forget ? std::vector<std::string>() : addresses);
		if (forget)
			loader.look_in(addresses);
		loader.go_online();
		loader.want(game, art);
		size_t levels = 0;
		while (answers) {
			if (const auto got = loader.take())
				levels = got->levels.size(), answers--;
			std::this_thread::yield();
		}
		return levels;
	};
	const std::string mine = "http://mine/covers/", cover_url = mine + "45410830.jpg";
	// Its image is gone: the ready one goes too, for the next time.
	CHECK(load_from(rally, {}, Art::Cover, 2) == 0 && !fs::exists(ready));
	CHECK(load_from(rally, {}, Art::Cover, 1) == 0 && asked.empty());
	there[cover_url] = { 0, "" };
	CHECK(load_from(rally, { mine }, Art::Cover, 2) == 0 && asked.size() == 1 && !fs::exists("covers/45410830.web"));
	there[cover_url] = { 200, file.substr(9) };
	CHECK(load_from(rally, { mine }, Art::Cover, 2) == 0 && !fs::exists("covers/45410830.web"));
	there.clear();
	CHECK(load_from(rally, { mine }, Art::Cover, 2) == 0 && asked == (std::vector<std::string>{ cover_url, mine + "45410830.png" }));
	there[cover_url] = { 200, file };
	CHECK(load_from(rally, { mine }, Art::Cover, 1) == 0 && asked.empty());
	CHECK(load_from(rally, { mine }, Art::Cover, 2, true) == 5 && asked.size() == 1);
	CHECK(load_from(rally, { mine }, Art::Cover, 1) == 5 && asked.empty());
	there[mine + "45410830-wide.png"] = { 200, file };
	CHECK(load_from(rally, { mine }, Art::Wide, 2) == 3 && fs::exists("covers/45410830.wide"));
	const Game rom = { .kind = GameKind::Rom, .name = "He Run", .path = "hdd:/Roms/PS1/He Run/He Run.cue" };
	there[mine + "He%20Run.jpg"] = { 200, file };
	CHECK(load_from(rom, { mine }, Art::Cover, 2) == 5);

	// A server's game: not found while its ID isn't told, and looked for again once the server has more to tell.
	{
		asked.clear();
		CoverLoader loader("covers", nullptr, fetch, { mine });
		loader.set_servers({ "http://pc/" });
		loader.go_online();
		Game offered = { .name = "Rally", .path = "server:/1/default.xex", .server = 1 };
		const auto look = [&] {
			loader.want(offered);
			for (int i = 0; i < 400; i++) {
				if (const auto got = loader.take(); got && !got->levels.empty())
					return true;
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
			return false;
		};
		CHECK(!look());
		offered.title_id = 0x45410899;
		there[mine + "45410899.jpg"] = { 200, file };
		CHECK(!look() && asked.empty());
		loader.set_servers({ "http://pc/" });
		CHECK(look() && asked.size() == 3 && asked[0] == "http://pc/Covers/45410899.jpg" && asked[2] == mine + "45410899.jpg");
	}

	// Any picture from the internet, as a square, without waiting for the covers' turn.
	{
		const auto bring = [&](const std::string &url) -> std::optional<Image> {
			CoverLoader loader("covers", nullptr, fetch, {});
			loader.bring(url, 96);
			for (int i = 0; i < 400; i++) {
				if (auto image = loader.take_brought())
					return image;
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
			return std::nullopt;
		};
		there["https://face/1"] = { 200, file };
		there["https://face/2"] = { 200, "<html>Not here" };
		const auto face = bring("https://face/1");
		CHECK(face && face->width == 96 && face->height == 96 && face->pixels.size() == 96 * 96);
		CHECK(!bring("https://face/2") && !bring("https://face/3"));
	}

	// How each address does: with the user's games, or with others if theirs aren't there.
	{
		const auto try_with = [&](const std::string &address) {
			asked.clear();
			CoverLoader loader("covers", nullptr, fetch, { address });
			loader.try_addresses({ rally, rom });
			while (true) {
				if (const auto tried = loader.take_tried())
					return tried->first == address ? tried->second : CoversState::Trying;
				std::this_thread::yield();
			}
		};
		const std::string ids = "https://ids/{id}.png", names = "https://names/{system_}/{name}.png";
		CHECK(try_with(ids) == CoversState::Empty && asked.size() == 1 && asked[0] == "https://ids/45410830.png");
		there["https://ids/45410830.png"] = { 200, "<html>Not here" };
		CHECK(try_with(ids) == CoversState::Empty);
		there["https://ids/45410830.png"] = { 200, file };
		CHECK(try_with(ids) == CoversState::Works);
		there["https://ids/45410830.png"] = { 0, "" };
		CHECK(try_with(ids) == CoversState::Silent && asked.size() == 1);
		// A link goes to the image beside it, and only there.
		const std::string tobu = "https://names/Nintendo_-_Game_Boy/Tobu%20Tobu%20Girl%20%28World%29.png";
		there[tobu] = { 200, "../Other (World).png" };
		CHECK(try_with(names) == CoversState::Empty);
		there[tobu] = { 200, "Other (World).png" };
		there["https://names/Nintendo_-_Game_Boy/Other%20%28World%29.png"] = { 200, file };
		CHECK(try_with(names) == CoversState::Works);
		// A folder may list what it has, or not.
		CHECK(try_with("https://folder/") == CoversState::Empty);
		there["https://folder/45410830.png"] = { 200, file };
		CHECK(try_with("https://folder/") == CoversState::Works);
		there["https://folder/"] = { 200, "<html>" };
		CHECK(try_with("https://folder/") == CoversState::Works && asked.size() == 1);
		there["https://folder/"] = { 0, "" };
		CHECK(try_with("https://folder/") == CoversState::Silent && asked.size() == 1);
	}

	// Several, in order, each only for the games it says where to find.
	const std::string by_id = covers_url("art/{id}/cover.png"), by_name = covers_url("https://names/{system}/{name}.png");
	CHECK(by_id == "https://art/{id}/cover.png" && covers_url("http://art/x") == "http://art/x/" && covers_url("art/{id}/") == "https://art/{id}/" && covers_url("").empty() && covers_url("https://").empty());
	using Urls = std::vector<std::string>;
	CHECK(cover_urls(by_id, rally, Art::Cover) == Urls{ "https://art/45410830/cover.png" } && cover_urls(by_id, rally, Art::Wide).empty());
	CHECK(cover_urls(by_id, rom, Art::Cover).empty() && cover_urls(by_name, rally, Art::Cover).empty());
	Game other = { .kind = GameKind::Rom, .name = "B", .path = "hdd:/Roms/Game Boy/Tom & B.gbc" };
	other.system = "Game Boy";
	CHECK(cover_urls(by_name, other, Art::Cover) == Urls{ "https://names/Nintendo%20-%20Game%20Boy%20Color/Tom%20_%20B.png" });
	CHECK(cover_urls("https://names/{system_}/{name}.png", other, Art::Cover) == Urls{ "https://names/Nintendo_-_Game_Boy_Color/Tom%20_%20B.png" });
	other.path = "hdd:/Roms/Other/B.bin";
	other.system = "New";
	CHECK(cover_urls(by_name, other, Art::Cover) == Urls{ "https://names/New/B.png" });
	other.system.clear();
	CHECK(cover_urls(by_name, other, Art::Cover).empty());
	other.system = "New";
	CHECK(load_from(other, { by_id }, Art::Cover, 1) == 0 && asked.empty());
	there["https://names/New/B.png"] = { 0, "" };
	CHECK(load_from(other, { mine, by_id, by_name }, Art::Cover, 2) == 0 && (asked == Urls{ mine + "B.jpg", mine + "B.png", "https://names/New/B.png" }));
	CHECK(!fs::exists("covers/" + cover_name(other) + ".web"));
	there["https://names/New/B.png"] = { 200, file };
	there[mine + "B.jpg"] = { 500, "" };
	CHECK(load_from(other, { mine, by_id, by_name }, Art::Cover, 2) == 5 && asked.size() == 2);
	CHECK(shared_cover_name({ .name = "Tool", .path = "hdd:/Apps/Tool/default.xex" }).empty());

	rally.title_id = 0xFFFE07D1;
	CHECK(cover_name(rally).starts_with("app-"));
	fs::current_path(before);
	fs::remove_all(root);
}

// A key made for the test, in the place of the one that signs releases.
struct TestKey {
	mbedtls_entropy_context entropy;
	mbedtls_ctr_drbg_context random;
	mbedtls_pk_context key;
	std::string pem;
	TestKey()
	{
		mbedtls_entropy_init(&entropy);
		mbedtls_ctr_drbg_init(&random);
		mbedtls_pk_init(&key);
		unsigned char text[512];
		CHECK(mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, nullptr, 0) == 0);
		CHECK(mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) == 0);
		CHECK(mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(key), mbedtls_ctr_drbg_random, &random) == 0);
		CHECK(mbedtls_pk_write_pubkey_pem(&key, text, sizeof text) == 0);
		pem = reinterpret_cast<const char *>(text);
	}
	~TestKey()
	{
		mbedtls_pk_free(&key);
		mbedtls_ctr_drbg_free(&random);
		mbedtls_entropy_free(&entropy);
	}
	std::string sign(const std::string &text)
	{
		unsigned char hash[32], signature[MBEDTLS_PK_SIGNATURE_MAX_SIZE];
		size_t size = 0;
		CHECK(mbedtls_sha256(reinterpret_cast<const unsigned char *>(text.data()), text.size(), hash, 0) == 0);
		CHECK(mbedtls_pk_sign(&key, MBEDTLS_MD_SHA256, hash, sizeof hash, signature, sizeof signature, &size, mbedtls_ctr_drbg_random, &random) == 0);
		return { reinterpret_cast<const char *>(signature), size };
	}
};

static std::string plugin_json(const std::string &id, const std::string &version, const std::map<std::string, std::string> &files,
	const std::string &more = "", const std::string &launcher = "0.0.3")
{
	std::string list;
	for (const auto &[name, body] : files)
		list += (list.empty() ? "" : ",") + ("{\"name\":\"" + name + "\",\"size\":" + std::to_string(body.size()) + ",\"sha256\":\"" + sha256(body) + "\"}");
	return "{\"id\":\"" + id + "\",\"version\":\"" + version + "\",\"launcher\":\"" + launcher + "\",\"author\":\"me\",\"license\":\"MIT\","
		+ "\"url\":\"https://site/" + id + "-" + version + "/\",\"name\":{\"en\":\"Games\",\"pt-BR\":\"Jogos\"},\"note\":{\"en\":\"Plays\"},\"files\":["
		+ list + "]" + more + "}";
}

// The square is the one other encoders make of the same text, and phones' readers were tried with each address.
static void test_qr_code()
{
	const QrCode code = make_qr_code("https://github.com/Open-Xtreme-360/open-xtreme360/releases");
	uint32_t sum = 2166136261;
	for (int y = 0; y < code.size; y++) {
		for (int x = 0; x < code.size; x++)
			sum = (sum ^ (code.dark(x, y) ? '1' : '0')) * 16777619;
	}
	CHECK(code.size == 33 && sum == 3602996617u);
	// Support goes nowhere else. The address sums to itself, which was checked when it was written here.
	CHECK(BITCOIN == "bitcoin:BC1QP8ZTY39CFJZ2S42H2WKZ5LS2JX3ARF4KT4VUFN" && make_qr_code(BITCOIN).size == 29);
	uint32_t check = 0xFFFF;
	for (const char c : PIX.substr(0, PIX.size() - 4)) {
		check ^= static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8;
		for (int bit = 0; bit < 8; bit++)
			check = (check << 1 ^ (check >> 15) * 0x1021) & 0xFFFF;
	}
	CHECK(PIX_KEY == "dfc107e6-b3ef-4144-b8f7-2bee7e774e0e" && PIX.contains("0136" + std::string(PIX_KEY)) && make_qr_code(PIX).size == 41);
	CHECK(strtoul(std::string(PIX.substr(PIX.size() - 4)).c_str(), nullptr, 16) == check);
	CHECK(make_qr_code(std::string(17, 'a')).size == 21 && make_qr_code(std::string(18, 'a')).size == 25);
	CHECK(make_qr_code(std::string(QrCode::BYTES_MAX, 'a')).size == 41 && !make_qr_code(std::string(QrCode::BYTES_MAX + 1, 'a')).size);
}

static void test_plugin_format()
{
	// A plug-in is only turned off if the console stopped on it twice in a row.
	const PluginStops first = judge_stops("controllers\n", ""), second = judge_stops("a\ncontrollers\n", first.once);
	CHECK(first.once == "controllers\n" && first.off.empty() && second.once == "a\n" && second.off == "controllers\n");
	CHECK(judge_stops("", "a\n").off.empty() && !has_id("controllers\n", "control") && !has_id("", "") && has_id("a\nb", "b"));
	const std::string nes = R"(,"systems":[{"name":"NES","program":"nes.xex","extensions":["nes","unf"]}])";
	const auto good = parse_plugin(plugin_json("emulators", "0.1.0", { { "nes.xex", "XEX2" }, { "COPYING.txt", "GPL" } }, nes));
	CHECK(good && good->systems.size() == 1 && good->systems[0].extensions.size() == 2 && good->bytes() == 7);
	CHECK(good && good->name("pt-BR") == "Jogos" && good->name("fr") == "Games" && good->note("pt-BR") == "Plays");
	CHECK(good && parse_plugin(good->json) && parse_plugin(good->json)->files[0].sha256 == good->files[0].sha256);
	const std::string app = R"(,"program":"app.xex")";
	CHECK(parse_plugin(plugin_json("browser", "1.0.0", { { "app.xex", "X" } }, app)));
	// Nothing to do, a program that isn't there, and names that would leave the folder or hide.
	CHECK(!parse_plugin(plugin_json("browser", "1.0.0", { { "app.xex", "X" } })));
	CHECK(!parse_plugin(plugin_json("browser", "1.0.0", { { "other.xex", "X" } }, app)));
	for (const char *const name : { "../app.xex", "a/b", "a\\\\b", ".hidden", "plugin.json", "", "c:", "name-that-is-much-longer-than-fatx-can-take.xex" })
		CHECK(!parse_plugin(plugin_json("browser", "1.0.0", { { "app.xex", "X" }, { name, "X" } }, app)));
	for (const char *const id : { "", "..", "a/b", "Upper", "a b", "x.new" })
		CHECK(!parse_plugin(plugin_json(id, "1.0.0", { { "app.xex", "X" } }, app)));
	const auto reads = parse_plugin(plugin_json("notepad", "1.0.0", { { "app.xex", "X" } }, app + ",\"opens\":[\"txt\",\"log\"]"));
	CHECK(reads && reads->can_open("a.txt") && reads->can_open("DEFAULT.LOG") && reads->can_open("a.b.txt") && !reads->can_open("a.txt.bak") && !reads->can_open("txt") && !reads->can_open(".txt") && !reads->can_open("a."));
	CHECK(!parse_plugin(plugin_json("notepad", "1.0.0", { { "app.xex", "X" } }, app + ",\"opens\":[\"../x\"]")) && !good->can_open("a.nes"));
	const auto stays = parse_plugin(plugin_json("controllers", "1.0.0", { { "a.xex", "X" } }, ",\"resident\":\"a.xex\""));
	const auto told = parse_plugin(plugin_json("browser", "1.0.0", { { "app.xex", "X" } }, app + ",\"help\":{\"en\":[\"One\",2,\"Two\"]}"));
	CHECK(told && told->how_to_use("pt-BR") == std::vector<std::string>({ "One", "Two" }) && stays->how_to_use("en").empty());
	CHECK(stays && stays->resident == "a.xex" && stays->file("a.xex") && !stays->file("b.xex") && !parse_plugin(plugin_json("controllers", "1.0.0", { { "a.xex", "X" } }, ",\"resident\":\"b.xex\"")));
	CHECK(!parse_plugin(plugin_json("browser", "one", { { "app.xex", "X" } }, app)) && !parse_plugin("") && !parse_plugin("[]") && !parse_plugin("{}"));
	CHECK(!parse_catalog("{}") && !parse_catalog(R"({"app":"xtreme360","number":1})") && !parse_catalog(R"({"app":"xtreme360-plugins","number":0})"));
	const auto catalog = parse_catalog(R"({"app":"xtreme360-plugins","number":3,"plugins":[{"id":"from the future"},)"
		+ plugin_json("browser", "1.0.0", { { "app.xex", "X" } }, app) + "]}");
	CHECK(catalog && catalog->number == 3 && catalog->plugins.size() == 1);
}

static void test_game_server()
{
	CHECK(server_url("192.168.0.5:8360") == "http://192.168.0.5:8360/" && server_url("https://a.b/c/") == "https://a.b/c/");
	CHECK(server_url("").empty() && server_url("http://").empty() && server_url("ftp://a").empty() && server_url("a\nb").empty());
	CHECK(shown_url("http://me:secret@a.b:80/games/") == "a.b:80/games/" && shown_url("http://a.b/x@y/") == "a.b/x@y/");
	CHECK(url_of("http://a/", "Roms/PS1/A b#1.cue") == "http://a/Roms/PS1/A%20b%231.cue");

	const auto index = parse_server(R"({"format":"xtreme360-games-1","name":"Mine","games":[
		{"id":"a1","name":"Jogo","system":"PS1","size":10,"files":".xtreme360/a1.json"},
		{"id":"../x","name":"Bad","size":1,"files":"x.json"},{"id":"b","name":"Bad","size":1,"files":"../x.json"},{"id":"c","name":"Bad","files":"x.json"}]})");
	CHECK(index && index->name == "Mine" && index->games.size() == 1 && index->games[0].system == "PS1" && index->games[0].bytes == 10);
	const auto more = parse_server(R"({"format":"xtreme360-games-1","name":"M","games":[
		{"id":"a","name":"A","size":1,"files":"a","path":"Games/A/default.xex","title":"45410830"},{"id":"b","streaming":false,"name":"B","size":1,"files":"b","path":"../x","title":"zz"}]})");
	CHECK(more && more->games[0].path == "Games/A/default.xex" && more->games[0].title_id == 0x45410830 && more->games[1].path.empty() && !more->games[1].title_id);
	CHECK(more && more->games[0].streaming && !more->games[1].streaming);
	const auto streams = [](const char *said) {
		const auto one = parse_server(std::string(R"({"format":"xtreme360-games-1","name":"M",)") + said + R"("games":[]})");
		return one && one->streaming;
	};
	CHECK(streams("\"streaming\":true,") && !streams("\"streaming\":false,") && !streams("") && !streams("\"streaming\":\"on\","));
	CHECK(!parse_server("{}") && !parse_server("") && !parse_server(R"({"format":"other","games":[]})"));

	const std::string hash(64, 'a');
	const auto list = [&](const std::string &path, const std::string &size = "5", const std::string &blocks = "1") {
		return parse_server_files(R"({"block":4194304,"files":[{"path":")" + path + R"(","size":)" + size + R"(,"blocks":[)" + (blocks == "1" ? "\"" + hash + "\"" : blocks) + "]}]}");
	};
	CHECK(list("Games/Mine/default.xex") && list("Roms/PS1/a.cue") && list("Content/0000000000000000/584109FF/000D0000/ABC") && list("Content/0000000000000000/545408A7/00000002/ABC") && list("Roms/NES/empty.nes", "0", ""));
	for (const char *const path : { "default.xex", "Games/default.xex", "Games/../launch.ini", "Games/a/../../launch.ini", "/Games/a/b", "Games//a/b", "hdd:/Games/a/b",
			 "Xtreme360/a/default.xex", "Content/E000012345678901/584109FF/00000001/save", "Content/0000000000000000/584109FF/00000001/ABC",
			 "Content/0000000000000000/FFFE07D1/00010000/ABC", "Games\\a\\b\\c" })
		CHECK(!list(path));
	CHECK(!list("Roms/NES/a.nes", "4194305") && !list("Roms/NES/a.nes", "-1") && !list("Roms/NES/a.nes", "5", "\"zz\"") && !list("Roms/NES/a.nes", "5000000000"));
}

void test_game_servers()
{
	GameServers servers([](const Get &get) -> HttpAnswer {
		if (get.url == "http://good/games.json")
			return { 200, R"({"format":"xtreme360-games-1","name":"Mine","games":[{"id":"a","name":"A","system":"NES","size":1,"files":"a.json"}]})" };
		if (get.url == "http://locked/games.json")
			return { 401, "" };
		return get.url == "http://page/games.json" ? HttpAnswer{ 200, "<html>" } : HttpAnswer{};
	});
	const auto settled = [&] {
		for (int i = 0; i < 500; i++) {
			const auto list = servers.list();
			if (std::none_of(list.begin(), list.end(), [](const GameServer &one) { return one.state == GameServer::Looking; }))
				return list;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		return servers.list();
	};
	servers.look({ "http://good/", "http://locked/", "http://page/", "http://off/" });
	const auto list = settled();
	CHECK(list.size() == 4 && list[0].state == GameServer::Ready && list[0].index->games.size() == 1);
	CHECK(list[1].state == GameServer::Refused && list[2].state == GameServer::NotOne && list[3].state == GameServer::Unreachable);
	// What they have is put in order on that thread too.
	const auto shelf_of = [&](size_t count) {
		for (int i = 0; i < 500 && servers.shelf()->games.size() != count; i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		return servers.shelf();
	};
	const auto shelf = shelf_of(1);
	CHECK(shelf->games.size() == 1 && shelf->games[0].server == 1 && shelf->url(0) == "http://good/" && shelf->source(0).files == "a.json");
	const uint32_t changes = servers.changes();
	servers.look({ "http://good/" });
	CHECK(servers.list().size() == 1 && servers.list()[0].index->name == "Mine" && servers.changes() > changes);
	(void)settled();
	servers.look({});
	CHECK(shelf_of(0)->games.empty());

	// Opening Games asks again, but not each time.
	std::atomic<int> asked = 0;
	GameServers again([&](const Get &) { asked++; return HttpAnswer{}; });
	again.look({ "http://good/" });
	for (int i = 0; i < 500 && !asked; i++)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	again.look_again();
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	CHECK(asked == 1);

	Settings settings;
	settings.games_shown = GamesShown::Servers;
	settings.covers = { "http://good/covers/" };
	settings.servers = { "http://good/", "https://me:secret@other.example/games/" };
	CHECK(parse_settings(write_settings(settings)) == settings);
	CHECK(parse_settings(R"({"servers":["", 5, "ftp://x/", "good"]})").servers == std::vector<std::string>{ "http://good/" });
}

static void test_speed_history()
{
	CHECK(covers_json({}) == "[]");
	const std::string told = covers_json({ { "https://example.com/{id}.png", CoversState::Works }, { "https://a:secret@example.com/\"x/", CoversState::Silent } });
	CHECK(told.starts_with(R"([{"address":")") && told.contains(R"("state":"works"},{"address":")") && told.contains(R"(\"x)") && !told.contains("secret") && told.ends_with(R"("state":"no_answer"}])"));
	SpeedHistory speeds;
	CHECK(!speeds.now() && !speeds.average() && !speeds.highest());
	for (uint32_t i = 1; i <= 200; i++) {
		for (int frame = 0; frame < 4; frame++)
			speeds.follow(i * 10, i * 1000, 0.25f);
	}
	CHECK(speeds.size() == SpeedHistory::SECONDS && speeds.now() == 200'000 && speeds.ago(119) == 81'000 && speeds.peak() == 200'000 && speeds.average() == 193'000);
	// Nothing came, though it still tells the last speed. The time that's left goes by those that had some.
	speeds.follow(2000, 200'000, 1);
	CHECK(!speeds.now() && speeds.ago(1) == 200'000 && speeds.average() == 193'500);
	speeds.follow(2000, 0, 30); // a frame that took long is one
	CHECK(speeds.ago(2) == 200'000 && speeds.part() < 1);
	// With nothing coming it ends up still, and goes on from there.
	for (int i = 0; i < 3; i++) {
		CHECK(!speeds.still());
		speeds.follow(2000, 0, 1);
	}
	for (int i = 0; i < 300; i++)
		speeds.follow(2000, 200'000, 0.25f);
	CHECK(speeds.still() && speeds.ago(4) == 0 && speeds.ago(5) == 200'000);
	const float part = speeds.part();
	speeds.follow(2001, 50'000, 0);
	CHECK(!speeds.still() && speeds.part() == part);
	speeds.follow(2001, 50'000, 1);
	CHECK(speeds.now() == 50'000 && speeds.ago(6) == 200'000);
	speeds.clear();
	CHECK(!speeds.size() && !speeds.peak() && !speeds.still());
}

static void test_shelf()
{
	const auto index = std::make_shared<ServerIndex>();
	const auto add = [&](const char *id, const char *name, const char *system, uint64_t bytes, const char *path, uint32_t title = 0) {
		index->games.push_back({ .id = id, .name = name, .system = system, .bytes = bytes, .files = "x", .path = path, .title_id = title });
	};
	add("a", "Órbita", "Xbox 360", 30, "Games/Orbita/default.xex", 0x45410830);
	add("b", "Zebra (USA)", "GBC", 10, "Roms/GBC/Zebra (USA).gbc");
	add("c", "Alfa", "Xbox", 20, "Games/Alfa/default.xex", 0x45410831);
	add("d", "Long Game Disc 1", "Xbox 360", 0, "Games/Long 1/default.xex", 0x45410832);
	add("e", "Long Game Disc 2", "Xbox 360", 40, "Games/Long 2/default.xex", 0x45410832);
	add("f", "Old List", "PS1", 50, "");
	const auto other = std::make_shared<ServerIndex>(*index);
	const auto shelf = make_shelf({ { index, "http://one/" }, { other, "http://two/" } });
	// What an assistant is told, in one line and with no address, as that may have a password.
	CHECK(found_json(*shelf, "zeb") == R"x({"total":1,"games":[{"id":"b","name":"Zebra (USA)","system":"GBC","bytes":10}]})x");
	CHECK(found_json(*shelf, "").starts_with(R"({"total":6,)") && found_json(Shelf(), "a") == R"({"total":0,"games":[]})");
	const Download coming = { "http://me:secret@one/", index->games[1], Download::Retrying, Download::Network, 4, 10, 0, 3 };
	CHECK(downloads_json({ coming }) == R"x([{"id":"b","name":"Zebra (USA)","state":"trying_again","why":"network","done":4,"total":10,"bytes_a_second":0}])x" && downloads_json({}) == "[]");
	// Only an Xbox 360 game, and only from a server that says so.
	const auto allowed = std::make_shared<ServerIndex>(*index);
	allowed->streaming = true;
	const auto streamed = [&](const std::shared_ptr<ServerIndex> &from, const char *url) {
		const auto one = make_shelf({ { from, url } });
		std::string all;
		for (size_t i = 0; i < one->games.size(); i++)
			all += one->streams(i) ? server_id(one->games[i]) : "";
		std::sort(all.begin(), all.end());
		return all;
	};
	// In two servers, it's the one that allows it that shows, whichever comes first.
	for (const bool first : { false, true }) {
		const auto both = make_shelf({ { first ? allowed : index, "http://one/" }, { first ? index : allowed, "http://two/" } });
		for (size_t i = 0; i < both->games.size(); i++) {
			const bool folder = both->games[i].kind == GameKind::Folder;
			CHECK(both->streams(i) == folder && both->url(i) == (folder && !first ? "http://two/" : "http://one/"));
		}
	}
	CHECK(streamed(index, "http://one/").empty() && streamed(allowed, "http://one/") == "ade" && streamed(allowed, "https://one/").empty());
	const auto ids = [&](const std::vector<uint32_t> &places) {
		std::string all;
		for (const uint32_t at : places)
			all += server_id(shelf->games[at]);
		return all;
	};
	// Each once, though both have it.
	const std::vector<bool> none(6);
	CHECK(shelf->games.size() == 6 && shelf->games[0].server == 1 && ids(pick_from_shelf(*shelf, none, "", SortOrder::Name, false)) == "cdefab");
	CHECK(ids(pick_from_shelf(*shelf, none, "", SortOrder::Name, true)) == "bafedc" && ids(pick_from_shelf(*shelf, none, "", SortOrder::LastPlayed, true)) == "cdefab");
	CHECK(ids(pick_from_shelf(*shelf, none, "", SortOrder::Size, false)) == "feacbd" && ids(pick_from_shelf(*shelf, none, "", SortOrder::Size, true)) == "bcaefd");
	CHECK(ids(pick_from_shelf(*shelf, none, "orb", SortOrder::Name, false)) == "a" && ids(pick_from_shelf(*shelf, none, " 2  LONG ", SortOrder::Name, false)) == "e");
	CHECK(pick_from_shelf(*shelf, none, "orbitazebra", SortOrder::Name, false).empty() && pick_from_shelf(*shelf, none, "1\nlong", SortOrder::Name, false).empty());
	// A ROM's name and system are as the library has them, and its file's is what its cover goes by.
	const Game &zebra = shelf->games[*shelf->find("b")];
	CHECK(zebra.kind == GameKind::Rom && zebra.name == "Zebra" && zebra.system == "Game Boy" && shared_cover_name(zebra) == "Zebra (USA)" && !shelf->find("x"));
	CHECK(cover_urls("https://names/{system}/{name}.png", zebra, Art::Cover) == std::vector<std::string>{ "https://names/Nintendo%20-%20Game%20Boy%20Color/Zebra%20%28USA%29.png" });
	// On a drive: in the same place, kept another way, one disc of two, and with an old list.
	const auto here = [&](Game game) {
		std::string all;
		const std::vector<bool> found = find_on_shelf(*shelf, { game });
		for (size_t i = 0; i < found.size(); i++)
			all += found[i] ? server_id(shelf->games[i]) : std::string_view();
		return all;
	};
	CHECK(here({ .kind = GameKind::Rom, .name = "Zebra", .path = "usb0:/roms/gbc/zebra (usa).GBC" }) == "b");
	CHECK(here({ .kind = GameKind::GameOnDemand, .title_id = 0x45410830, .name = "Orbit", .path = "hdd:/Content/0000000000000000/45410830/00007000/X" }) == "a");
	CHECK(here({ .title_id = 0x45410832, .name = "Long Game", .path = "hdd:/Games/Long 1/default.xex" }) == "d");
	CHECK(here({ .kind = GameKind::Rom, .name = "old list", .path = "hdd:/Roms/PS1/x.cue" }) == "f" && here({ .name = "Old List", .path = "hdd:/Games/Old/default.xex" }).empty());
}

// Asked again by themselves: one that was off, and one that has more games, without a word if nothing's new.
static void test_servers_again()
{
	std::mutex mutex;
	std::string body;
	std::atomic<int> asked = 0;
	GameServers servers([&](const Get &) {
		const std::lock_guard lock(mutex);
		asked++;
		return body.empty() ? HttpAnswer{ 0, "" } : HttpAnswer{ 200, body };
	}, nullptr, { std::chrono::milliseconds(20), std::chrono::milliseconds(20) });
	const auto until = [](const auto &done) {
		for (int i = 0; i < 1000 && !done(); i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		return done();
	};
	const auto games = [&](const char *list) {
		const std::lock_guard lock(mutex);
		body = std::string(R"({"format":"xtreme360-games-1","name":"M","games":[)") + list + "]}";
	};
	servers.look({ "http://pc/" });
	CHECK(until([&] { return asked > 2; }) && servers.list()[0].state == GameServer::Unreachable);
	games(R"({"id":"a","name":"A","size":1,"files":"a"})");
	CHECK(until([&] { return servers.shelf()->games.size() == 1; }));
	const int before = asked;
	const auto shelf = servers.shelf();
	const uint32_t changes = servers.changes();
	CHECK(until([&] { return asked > before + 3; }) && servers.shelf() == shelf && servers.changes() == changes);
	games(R"({"id":"a","name":"A","size":1,"files":"a"},{"id":"b","name":"B","size":1,"files":"b"})");
	CHECK(until([&] { return servers.shelf()->games.size() == 2; }));
}

static void test_downloads()
{
	const fs::path before = fs::current_path(), root = fs::temp_directory_path() / "xtreme360-downloads-test";
	fs::remove_all(root);
	fs::create_directories(root / "hdd" / "Xtreme360");
	fs::current_path(root);
	// A game of two files, one of them longer than two blocks.
	std::string big(SERVER_BLOCK * 2 + 12345, '\0');
	for (size_t i = 0; i < big.size(); i++)
		big[i] = static_cast<char>(i * 31 + i / 4096);
	std::map<std::string, std::string> site = { { "http://s/Roms/PS1/My%20Game/track.bin", big }, { "http://s/Roms/PS1/My%20Game/game.cue", "FILE" } };
	const auto blocks = [](const std::string &file) {
		std::string text;
		for (size_t at = 0; at < file.size(); at += SERVER_BLOCK)
			text += (at ? ",\"" : "\"") + sha256(file.substr(at, SERVER_BLOCK)) + "\"";
		return text;
	};
	const auto describe = [&](const std::string &name, const std::string &file) {
		return R"({"path":"Roms/PS1/My Game/)" + name + R"(","size":)" + std::to_string(file.size()) + R"(,"blocks":[)" + blocks(file) + "]}";
	};
	site["http://s/a.json"] = R"({"block":4194304,"files":[)" + describe("track.bin", big) + "," + describe("game.cue", "FILE") + "]}";
	struct Network {
		std::mutex mutex;
		int drops = 0, wrongs = 0; // how many more times it drops halfway, or a byte comes wrong
		bool up = true, slow = false;
		std::vector<uint64_t> asked;
	} network;
	static uint64_t free_space;
	free_space = 100'000'000'000;
	const auto open = [&] {
		DownloadSettings settings;
		settings.drive = "hdd/";
		settings.folder = "hdd/Xtreme360/downloads";
		settings.first_wait_ms = 2;
		settings.free_bytes = [](const std::string &) { return free_space; };
		settings.fetch = [&](const Get &get) {
			const std::lock_guard lock(network.mutex);
			const auto file = site.find(get.url);
			return !network.up ? HttpAnswer{} : file == site.end() ? HttpAnswer{ 404, "" } : HttpAnswer{ 200, file->second };
		};
		settings.pull = [&](const Stream &stream) -> StreamEnd {
			std::string body;
			bool drop = false, slow = false;
			{
				const std::lock_guard lock(network.mutex);
				network.asked.push_back(stream.from);
				const auto file = site.find(stream.url);
				if (!network.up || file == site.end())
					return { network.up ? 404 : 0, false };
				body = file->second.substr(static_cast<size_t>(stream.from));
				slow = network.slow;
				if (body.size() > 1000 && network.drops && network.drops--) {
					drop = true;
					body.resize(body.size() / 2);
				} else if (body.size() > 1000 && network.wrongs && network.wrongs--) {
					body[500] ^= 1;
				}
			}
			for (size_t at = 0; at < body.size(); at += 100'000) {
				if (*stream.stop || !stream.take(std::string_view(body).substr(at, 100'000)))
					return { 206, false };
				if (slow)
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
			return { 206, !drop };
		};
		return std::make_unique<Downloads>(std::move(settings));
	};
	const ServerGame game = { "a", "My Game", "PS1", big.size() + 4, "a.json" };
	const auto reaches = [](const Downloads &downloads, Download::State state, Download::Error error = Download::None) {
		for (int i = 0; i < 20000; i++) {
			const auto list = downloads.list();
			if (!list.empty() && list[0].state == state && list[0].error == error)
				return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return false;
	};
	const std::string cue = "hdd/Roms/PS1/My Game/game.cue", track = "hdd/Roms/PS1/My Game/track.bin";
	const auto clean = [&] { fs::remove_all("hdd/Roms"); };
	{
		// It drops three times and brings a wrong block twice, and the game is whole all the same.
		network.drops = 3;
		network.wrongs = 2;
		auto downloads = open();
		downloads->add("http://s/", game);
		CHECK(reaches(*downloads, Download::Done) && downloads->arrived() == 1);
		CHECK(load_file(track, big.size()) == big && load_file(cue, 10) == "FILE");
		CHECK(downloads->list()[0].done == big.size() + 4 && network.asked.size() > 4);
		CHECK(fs::is_empty("hdd/Xtreme360/downloads") || !fs::exists("hdd/Xtreme360/downloads/" + sha256("http://s/\na").substr(0, 16)));
	}
	clean();
	{
		// Turned off halfway, and on again: what was whole isn't asked for again.
		network.slow = true;
		auto downloads = open();
		CHECK(downloads->list().empty());
		downloads->add("http://s/", game);
		for (int i = 0; i < 20000 && (downloads->list().empty() || downloads->list()[0].done < SERVER_BLOCK); i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		downloads.reset();
		CHECK(!fs::exists(cue) && !fs::exists(track));
		network.slow = false;
		network.asked.clear();
		downloads = open();
		CHECK(reaches(*downloads, Download::Done) && load_file(track, big.size()) == big);
		CHECK(!network.asked.empty() && network.asked[0] >= SERVER_BLOCK && network.asked[0] % SERVER_BLOCK == 0);
	}
	clean();
	{
		// With no network it keeps trying, and goes on by itself when there's one.
		network.up = false;
		auto downloads = open();
		downloads->add("http://s/", game);
		CHECK(reaches(*downloads, Download::Retrying, Download::Network));
		{
			const std::lock_guard lock(network.mutex);
			network.up = true;
		}
		CHECK(reaches(*downloads, Download::Done));
	}
	clean();
	{
		// Paused, it stays so through a restart. Removed, nothing of it stays.
		network.slow = true;
		auto downloads = open();
		downloads->add("http://s/", game);
		CHECK(reaches(*downloads, Download::Running));
		for (int i = 0; i < 5000 && !downloads->list().at(0).done; i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		downloads->pause("a");
		CHECK(reaches(*downloads, Download::Paused));
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		const uint64_t done = downloads->list().at(0).done;
		downloads.reset();
		downloads = open();
		// It still shows how much has come.
		CHECK(reaches(*downloads, Download::Paused) && done && downloads->list().at(0).done == done);
		downloads->remove("a");
		for (int i = 0; i < 5000 && fs::exists("hdd/Xtreme360/downloads/" + sha256("http://s/\na").substr(0, 16)); i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		CHECK(downloads->list().empty() && !fs::exists("hdd/Xtreme360/downloads/" + sha256("http://s/\na").substr(0, 16)));
		network.slow = false;
	}
	{
		// No room, something else already there, always wrong, gone from the server.
		const auto fails = [&](Download::Error error) {
			auto downloads = open();
			downloads->add("http://s/", game);
			const bool failed = reaches(*downloads, Download::Failed, error);
			downloads->remove("a");
			for (int i = 0; i < 5000 && !fs::is_empty("hdd/Xtreme360/downloads") && !fs::exists(cue) && i < 20; i++)
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			return failed;
		};
		free_space = 1'000'000;
		CHECK(fails(Download::NoSpace));
		free_space = 100'000'000'000;
		fs::create_directories("hdd/Roms/PS1/My Game");
		std::ofstream(cue) << "another";
		CHECK(fails(Download::Exists) && load_file(cue, 10) == "another");
		clean();
		network.wrongs = 1000;
		CHECK(fails(Download::Damaged) && !fs::exists(track));
		network.wrongs = 0;
		site.erase("http://s/Roms/PS1/My%20Game/track.bin");
		CHECK(fails(Download::Server));
	}
	{
		// Held for something else, it stops, asks for nothing, and then goes on from the whole blocks it had.
		fs::remove_all(root / "hdd");
		fs::create_directories(root / "hdd" / "Xtreme360");
		{
			const std::lock_guard lock(network.mutex);
			network.up = network.slow = true;
			site["http://s/Roms/PS1/My%20Game/track.bin"] = big;
			network.drops = network.wrongs = 0;
			network.asked.clear();
		}
		const auto downloads = open();
		downloads->add("http://s/", game);
		for (int i = 0; i < 20000 && (downloads->list().empty() || downloads->list()[0].done < SERVER_BLOCK); i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		downloads->hold(true);
		CHECK(reaches(*downloads, Download::Waiting));
		std::this_thread::sleep_for(std::chrono::milliseconds(60));
		const auto asked = [&] {
			const std::lock_guard lock(network.mutex);
			return network.asked.size();
		};
		const size_t then = asked();
		std::this_thread::sleep_for(std::chrono::milliseconds(60));
		CHECK(asked() == then && downloads->list()[0].state == Download::Waiting);
		downloads->hold(false);
		CHECK(reaches(*downloads, Download::Done) && load_file("hdd/Roms/PS1/My Game/track.bin", big.size() + 1) == big);
		const std::lock_guard lock(network.mutex);
		CHECK(network.asked[then] >= SERVER_BLOCK);
		network.slow = false;
	}
	fs::current_path(before);
	fs::remove_all(root);
}

static void test_plugin_store()
{
	const fs::path before = fs::current_path(), root = fs::temp_directory_path() / "xtreme360-plugins-test";
	fs::remove_all(root);
	fs::create_directories(root);
	fs::current_path(root);
	TestKey key, other;
	std::map<std::string, std::string> site;
	const std::string app = R"(,"program":"app.xex")";
	const auto publish = [&](int number, const std::string &version, const std::string &body, TestKey &by, const std::string &launcher = "0.0.3") {
		const std::string text = R"({"app":"xtreme360-plugins","number":)" + std::to_string(number) + ",\"plugins\":["
			+ plugin_json("browser", version, { { "app.xex", body }, { "font.ttf", "font" } }, app, launcher) + "]}";
		site["list"] = text;
		site["list.sig"] = by.sign(text);
		site["https://site/browser-" + version + "/app.xex"] = body;
		site["https://site/browser-" + version + "/font.ttf"] = "font";
	};
	const auto open = [&] {
		return std::make_unique<PluginStore>(PluginSettings{ "plugins", "0.0.3", "list", key.pem, [&](const Get &get) {
			const auto file = site.find(get.url);
			return file == site.end() || file->second.size() > get.bytes_max ? HttpAnswer{} : HttpAnswer{ 200, file->second };
		} });
	};
	const auto wait = [](const PluginStore &store) {
		while (store.status().state != PluginStatus::Idle)
			std::this_thread::yield();
	};
	const auto ends = [&](const PluginStore &store, UpdateStatus::Error error) {
		wait(store);
		return store.status().error == error;
	};
	{
		auto store = open();
		store->look();
		CHECK(ends(*store, UpdateStatus::Network) && store->available().empty());
		publish(2, "1.0.0", "first", other);
		store->look();
		CHECK(ends(*store, UpdateStatus::Untrusted) && store->available().empty());
		publish(2, "1.0.0", "first", key);
		store->look();
		wait(*store);
		CHECK(store->available().size() == 1 && store->installed().empty());
		store->install("browser");
		wait(*store);
		CHECK(store->installed().size() == 1 && load_file("plugins/browser/app.xex", 100) == "first" && load_file("plugins/browser/font.ttf", 100) == "font");
	}
	{
		// With no network, the last catalog still shows, and an older one is refused.
		const auto newest = site;
		site.clear();
		auto store = open();
		wait(*store);
		CHECK(store->available().size() == 1 && store->installed().size() == 1);
		publish(1, "0.9.0", "older", key);
		store->look();
		CHECK(ends(*store, UpdateStatus::Untrusted) && store->available()[0].version == "1.0.0");
		// A file that isn't the one that was signed leaves the installed one alone.
		publish(3, "1.1.0", "second", key);
		site["https://site/browser-1.1.0/app.xex"] = "sec0nd";
		store->look();
		store->install("browser");
		CHECK(ends(*store, UpdateStatus::Untrusted) && store->installed()[0].version == "1.0.0" && load_file("plugins/browser/app.xex", 100) == "first");
		CHECK(!fs::exists("plugins/browser.new"));
		site["https://site/browser-1.1.0/app.xex"] = "second";
		std::ofstream("plugins/browser/user-favorites.txt") << "mine";
		std::ofstream("plugins/browser/old.log") << "old";
		store->install("browser");
		wait(*store);
		CHECK(load_file("plugins/browser/user-favorites.txt", 100) == "mine" && !fs::exists("plugins/browser/old.log"));
		CHECK(store->installed()[0].version == "1.1.0" && load_file("plugins/browser/app.xex", 100) == "second");
		// For a newer launcher than this.
		publish(4, "2.0.0", "third", key, "9.0.0");
		store->look();
		wait(*store);
		CHECK(store->available().empty() && store->installed().size() == 1);
		store->remove("browser");
		wait(*store);
		CHECK(store->installed().empty() && !fs::exists("plugins/browser/app.xex") && !fs::exists("plugins/browser/plugin.json"));
		// Installed again, it finds what was the user's, even if an earlier try stopped after taking it.
		CHECK(load_file("plugins/browser/user-favorites.txt", 100) == "mine");
		fs::create_directories("plugins/browser.new");
		fs::rename("plugins/browser/user-favorites.txt", "plugins/browser.new/user-favorites.txt");
		publish(5, "1.2.0", "fourth", key);
		store->look();
		store->install("browser");
		wait(*store);
		CHECK(load_file("plugins/browser/app.xex", 100) == "fourth" && load_file("plugins/browser/user-favorites.txt", 100) == "mine");
		store.reset();
		fs::remove_all("plugins/browser");
	}
	{
		// Turned off between taking the old one away and putting the new one in its place, and while the new one came.
		const auto put = [](const std::string &folder, const std::string &description) {
			fs::create_directories("plugins/" + folder);
			std::ofstream("plugins/" + folder + "/app.xex") << "X";
			if (!description.empty())
				std::ofstream("plugins/" + folder + "/plugin.json") << description;
		};
		put("whole.new", plugin_json("whole", "1.0.0", { { "app.xex", "X" } }, app));
		put("whole", "");
		put("half.new", "");
		put("half", plugin_json("half", "1.0.0", { { "app.xex", "X" } }, app));
		put("wrong", plugin_json("another", "1.0.0", { { "app.xex", "X" } }, app));
		auto store = open();
		wait(*store);
		const auto installed = store->installed();
		CHECK(installed.size() == 2 && installed[0].id == "half" && installed[1].id == "whole");
		CHECK(!fs::exists("plugins/whole.new") && !fs::exists("plugins/half.new") && fs::exists("plugins/whole/app.xex"));
	}
	fs::current_path(before);
	fs::remove_all(root);
}

static void test_free_games()
{
	const fs::path root = fs::temp_directory_path() / "xtreme360-free-games-test";
	fs::remove_all(root);
	fs::create_directories(root);
	// The list that's to be published is good as it is.
	const std::string listed = load_file(std::string(TESTS_FOLDER) + "/../plugins/games.json", 1 << 20);
	const auto real = parse_catalog(R"({"app":"xtreme360-plugins","number":1,"games":)" + listed + "}");
	CHECK(real && real->games.size() == 7);
	for (const FreeGame &game : real ? real->games : std::vector<FreeGame>())
		CHECK(game.notes.size() == 3 && make_qr_code(game.source).size > 0 && game.system.find('/') == std::string::npos);

	const std::string rom = "a whole game";
	std::map<std::string, std::string> with = { { "id", "city" }, { "name", "City" }, { "author", "Someone" }, { "license", "MIT" }, { "source", "https://site/city" }, { "system", "Game Boy" },
		{ "file", "City.gbc" }, { "sha256", sha256(rom) }, { "url", "https://site/city.bin" } };
	const auto text = [&](const std::string &name = "", const std::string &value = "") {
		auto all = with;
		if (!name.empty())
			all[name] = value;
		std::string json = R"({"note":{"en":"A game."},"size":)" + std::to_string(rom.size());
		for (const auto &[key, one] : all)
			json += ",\"" + key + "\":\"" + one + "\"";
		return R"({"app":"xtreme360-plugins","number":3,"plugins":[],"games":[)" + json + "}]}";
	};
	CHECK(parse_catalog(text())->games.size() == 1 && parse_catalog(text())->games[0].path() == "Game Boy/City.gbc");
	// With no credit, license or page, or going out of its folder, it isn't listed.
	for (const auto &[name, value] : std::initializer_list<std::pair<const char *, const char *>>{ { "author", "" }, { "license", "" }, { "source", "http://site" }, { "url", "http://site/a" },
			 { "system", ".." }, { "system", "a/b" }, { "file", "../a.gb" }, { "file", "" }, { "sha256", "12" }, { "id", "A/b" } })
		CHECK(parse_catalog(text(name, value))->games.empty());

	TestKey key;
	std::map<std::string, std::string> site = { { "list", text() }, { "list.sig", key.sign(text()) }, { "https://site/city.bin", "another game" } };
	PluginStore store({ (root / "plugins").string(), "0.0.3", "list", key.pem, [&](const Get &get) {
		const auto file = site.find(get.url);
		return file == site.end() ? HttpAnswer{} : HttpAnswer{ 200, file->second };
	}, nullptr, (root / "Roms").string() });
	const auto ends = [&](UpdateStatus::Error error) {
		while (store.status().state != PluginStatus::Idle)
			std::this_thread::yield();
		return store.status().error == error;
	};
	const fs::path file = root / "Roms/Game Boy/City.gbc";
	store.look();
	CHECK(ends(UpdateStatus::None) && store.games().size() == 1 && !store.games()[0].here);
	store.install("games/city");
	CHECK(ends(UpdateStatus::Untrusted) && !fs::exists(file));
	store.install("games/another");
	CHECK(ends(UpdateStatus::Untrusted));
	site["https://site/city.bin"] = rom;
	store.install("games/city");
	CHECK(ends(UpdateStatus::None) && load_file(file.string(), 100) == rom && store.games()[0].here && store.installed().empty());
	// Deleted from Games, it can come again; and one of the user's own with its name stays.
	fs::remove(file);
	const uint32_t before = store.changes();
	store.check_games();
	CHECK(ends(UpdateStatus::None) && !store.games()[0].here && store.changes() != before);
	std::ofstream(file) << "mine";
	store.install("games/city");
	CHECK(ends(UpdateStatus::None) && load_file(file.string(), 100) == "mine");
	fs::remove_all(root);
}

static void test_roms()
{
	const fs::path root = fs::temp_directory_path() / "xtreme360-roms-test";
	fs::remove_all(root);
	fs::create_directories(root / "NES" / "saves");
	fs::create_directories(root / "Portable");
	for (const char *const file : { "NES/Nova (World) [!].NES", "NES/readme.txt", "NES/saves/Nova.nes", "Portable/City.gbc", "Loose.nes", "(odd).nes" })
		std::ofstream(root / file) << "rom";
	LibraryRoots roots;
	roots.roms = { root.string(), (root / "not there").string() };
	CHECK(scan_library(roots).empty());
	roots.systems = { { "NES", { "nes" }, "nes.xex" }, { "Game Boy", { "gb", "gbc" }, "gb.xex" } };
	const auto games = scan_library(roots);
	CHECK(games.size() == 4 && games[1].name == "City" && games[1].system == "Game Boy" && games[2].name == "Loose" && games[3].name == "Nova");
	CHECK(games.size() == 4 && games[3].kind == GameKind::Rom && games[3].size_bytes == 3 && games[3].path.ends_with("[!].NES"));
	const SavedLibrary saved = { games, {} };
	const auto back = parse_library(write_library(saved)).games;
	CHECK(back.size() == 4 && back[1].system == "Game Boy" && back[1].kind == GameKind::Rom);
	CHECK(games.size() == 4 && game_files(games[1]).size() == 1 && game_items(games[1], "hdd:/", false)[0].to == "hdd:/Roms/Game Boy/City.gbc");

	// A CD is one game, whatever its files.
	const fs::path discs = root / "PS1" / "Long";
	fs::create_directories(discs);
	std::ofstream(discs / "Long.m3u") << "#EXTM3U\r\nLong (Disc 1).cue\r\nLong (Disc 2).cue\r\n../../NES/Nova (World) [!].NES\r\n";
	for (const char *const disc : { "1", "2" }) {
		const std::string name = std::string("Long (Disc ") + disc + ")";
		std::ofstream(discs / (name + ".cue")) << "  file \"" << name << ".bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
		std::ofstream(discs / (name + ".bin")) << "disc";
	}
	std::ofstream(root / "PS1" / "Alone (USA) (Disc 1).cue") << "FILE \"gone.bin\" BINARY\n";
	roots.systems = { { "PS1", { "m3u", "cue" }, "ps1.xex" } };
	const auto cds = scan_library(roots);
	CHECK(cds.size() == 2 && cds[0].name == "Alone (Disc 1)" && cds[1].name == "Long" && cds[1].size_bytes > 100);
	const auto files = cds.size() == 2 ? game_items(cds[1], "hdd:/", false) : std::vector<FileItem>();
	CHECK(files.size() == 5 && files.back().to == "hdd:/Roms/PS1/Long/Long.m3u" && files[0].to == "hdd:/Roms/PS1/Long/Long (Disc 2).bin");
	CHECK(cds.size() == 2 && game_files(cds[0]).size() == 1);
	fs::remove_all(root);
}

static void test_pad_names()
{
	CHECK(pad_name(0x35371093) == "GameSir Tegenaria Lite / T3 Lite" && pad_name(0x3537ABCD) == "GameSir");
	CHECK(pad_name(0x045E028E) == "Xbox 360" && pad_name(0x045E0000) == "Xbox 360" && pad_name(0x045E0B12) == "Xbox Series X|S");
	CHECK(pad_name(0) == "USB" && pad_name(0xFFFFFFFF) == "USB");
}

static void test_playtime()
{
	const auto played = parse_played("4210\nhdd:/Games/Long Game/default.xex\n");
	CHECK(played && played->seconds == 4210 && played->path == "hdd:/Games/Long Game/default.xex");
	for (const char *const text : { "", "\n", "12", "12\n", "12\n\n", "12\nhdd:/Games", "x\nhdd:/a\n", "-1\nhdd:/a\n", "12 \nhdd:/a\n", "99999999999\nhdd:/a\n", "1\na\nb\n" })
		CHECK(!parse_played(text));
	CHECK(minutes_played(29) == 0 && minutes_played(30) == 1 && minutes_played(3600) == 60 && minutes_played(3629) == 60);
}

// What's published has to be as short as the launcher shows it, in each language.
static void test_release_notes(const fs::path &releases)
{
	size_t files = 0;
	for (const auto &file : fs::directory_iterator(releases)) {
		const std::string text = load_file(file.path().string(), 65536);
		files++;
		for (const char *const language : { "English", "Português (Brasil)" }) {
			const auto notes = release_notes(text, language);
			bool good = notes.size() >= 2;
			for (const std::string &note : notes)
				good = good && note.size() <= 64 && note.find_first_of("*[]`#") == std::string::npos;
			if (!good)
				printf("%s: a line for each, of up to 64 bytes, in %s\n", file.path().string().c_str(), language);
			CHECK(good);
		}
		// None is left out for being one too many, nor shown only by what's in bold.
		size_t lines = 0;
		for (size_t at = text.find("\n- "); at != std::string::npos; at = text.find("\n- ", at + 1))
			lines++;
		CHECK(lines == release_notes(text, "English").size() + release_notes(text, "Português (Brasil)").size());
	}
	CHECK(files > 0);

	const std::string text = "**Beta** · [Português](#português)\r\n\r\n### New\r\n\r\n- **Plug-ins**, in [a tab](https://a.b/c) of `their` own\r\n- **Downloads:** installs copies of your games from a server of your own, and carries on\r\n"
		"\r\n### Changed\r\n- Not this\r\n### Português\r\n\r\nBeta\r\n- Um\r\n* Dois\r\n\r\n- \r\n- Três\r\n- 4\r\n- 5\r\n- 6";
	using Notes = std::vector<std::string>;
	CHECK(release_notes(text, "English") == (Notes{ "Plug-ins, in a tab of their own", "Downloads" }));
	CHECK(release_notes(text, "Português (Brasil)") == (Notes{ "Um", "Dois", "Três", "4", "5" }));
	CHECK(release_notes("", "English").empty() && release_notes("No list", "English").empty() && release_notes("- [a](b", "English") == Notes{ "a" });
	const Notes long_one = release_notes("- " + std::string(199, 'a') + "é" + std::string(5000, 'b'), "English");
	CHECK(long_one.size() == 1 && long_one[0] == std::string(199, 'a'));
	CHECK(notes_of("[{\"tag_name\":\"v0.0.3-beta\",\"body\":\"c\"},{\"tag_name\":\"v0.0.2-beta\",\"body\":\"b\"},{\"tag_name\":\"v0.0.1\"}]", { 0, 0, 2 }) == "b");
	CHECK(notes_of("[{\"tag_name\":\"v0.0.1\"}]", { 0, 0, 1 }).empty() && notes_of("{}", { 0, 0, 1 }).empty() && notes_of("", { 0, 0, 1 }).empty());
}

static void test_updater()
{
	CHECK(parse_version("0.0.1 beta") == (Version{ 0, 0, 1 }) && parse_version("v1.12.3-beta") == (Version{ 1, 12, 3 }));
	CHECK(!parse_version("") && !parse_version("1.2") && !parse_version("1..2") && !parse_version("1.-2.3") && !parse_version("99999999999.0.0"));
	CHECK(!newest_release("") && !newest_release("{}") && !newest_release("[]") && !newest_release("[{\"tag_name\":\"v9.0.0\"}]"));
	CHECK(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

	const fs::path before = fs::current_path(), root = fs::temp_directory_path() / "xtreme360-updater-test";
	fs::remove_all(root);
	fs::create_directories(root);
	fs::current_path(root);
	TestKey key, other;
	const std::string program = "XEX2 the new one", old = "XEX2 the old one";
	const auto describe = [&](const std::string &version, const std::string &app = "xtreme360") {
		return "{\"app\":\"" + app + "\",\"version\":\"" + version + "\",\"file\":\"Xtreme360.xex\",\"size\":" + std::to_string(program.size())
			+ ",\"sha256\":\"" + sha256(program) + "\"}";
	};
	const auto release = [](const std::string &tag, const std::string &folder) {
		std::string files;
		for (const char *const name : { "update.json", "update.json.sig", "Xtreme360.xex" })
			files += (files.empty() ? "" : ",") + ("{\"name\":\"" + std::string(name) + "\",\"browser_download_url\":\"" + folder + name + "\"}");
		return "{\"tag_name\":\"" + tag + "\",\"assets\":[" + files + "]}";
	};
	std::map<std::string, std::string> site;
	// Looks, installs if there's something to, and says how it ended.
	const auto run = [&](const std::string &running) {
		std::ofstream("default.xex", std::ios::binary) << old;
		fs::remove("previous.xex");
		Updater updater({ running, "list", key.pem, "default.xex", "previous.xex", [&](const Get &get) {
			const auto file = site.find(get.url);
			if (file == site.end() || file->second.size() > get.bytes_max)
				return HttpAnswer{};
			if (get.received)
				*get.received = file->second.size();
			return HttpAnswer{ 200, file->second };
		} });
		const auto wait = [&] {
			while (updater.status().state == UpdateStatus::Checking || updater.status().state == UpdateStatus::Downloading)
				std::this_thread::yield();
		};
		updater.install(); // nothing to install yet
		CHECK(updater.status().state == UpdateStatus::Idle);
		updater.check();
		wait();
		CHECK(load_file("default.xex", 100) == old);
		if (updater.status().state == UpdateStatus::Available) {
			updater.install();
			wait();
		}
		return updater.status();
	};
	const auto refused = [&](const std::string &running, UpdateStatus::Error error) {
		const UpdateStatus status = run(running);
		return status.state == UpdateStatus::Failed && status.error == error && load_file("default.xex", 100) == old;
	};
	const auto publish = [&](const std::string &description, const std::string &signature) {
		site = { { "list", "[" + release("v0.0.1-beta", "a/") + "," + release("v0.0.3-beta", "c/") + "," + release("v0.0.2-beta", "b/")
			+ ",{\"tag_name\":\"v0.0.4\",\"assets\":[]}]" }, { "c/update.json", description }, { "c/update.json.sig", signature }, { "c/Xtreme360.xex", program } };
	};
	CHECK(refused("0.0.1 beta", UpdateStatus::Network));
	const std::string good = describe("0.0.3");
	publish(good, key.sign(good));
	const UpdateStatus done = run("0.0.2 beta");
	CHECK(done.state == UpdateStatus::Installed && done.version == "0.0.3" && load_file("default.xex", 100) == program && load_file("previous.xex", 100) == old);
	CHECK(run("0.0.3 beta").state == UpdateStatus::Current && run("0.1.0").state == UpdateStatus::Current && load_file("default.xex", 100) == old);
	site["c/Xtreme360.xex"][5] ^= 1;
	CHECK(refused("0.0.1", UpdateStatus::Untrusted) && !fs::exists("previous.xex"));
	site["c/Xtreme360.xex"] = program.substr(1);
	CHECK(refused("0.0.1", UpdateStatus::Untrusted));
	site.erase("c/Xtreme360.xex");
	CHECK(refused("0.0.1", UpdateStatus::Network));
	publish(good, other.sign(good));
	CHECK(refused("0.0.1", UpdateStatus::Untrusted));
	publish(good, "");
	CHECK(refused("0.0.1", UpdateStatus::Untrusted));
	publish(good + " ", key.sign(good));
	CHECK(refused("0.0.1", UpdateStatus::Untrusted));
	// An old version, or something else, under a new release's name.
	for (const std::string &wrong : { describe("0.0.2"), describe("0.0.3", "other"), std::string("{}"), std::string("no") }) {
		publish(wrong, key.sign(wrong));
		CHECK(refused("0.0.1", UpdateStatus::Untrusted));
	}
	fs::current_path(before);
	fs::remove_all(root);
}

static void test_mapping()
{
	using namespace x360;
	PadProfile old;
	old.model[3] = 7;
	for (int i = 0; i < PadOutputCount; i++)
		old.from[i] = { FromButton, static_cast<uint8_t>(40 + i) };
	const auto button = [](uint32_t index) { return uint32_t{ FromButton } << 24 | index << 16; };
	const auto axis = [](PadSourceKind kind, uint32_t index) { return uint32_t{ kind } << 8 | index; };
	constexpr float FRAME = 1.0f / 60;
	const auto press = [&](PadMapping &mapping, uint32_t moved, float seconds = 0.2f) {
		mapping.update(0, FRAME);
		for (float at = 0; at < seconds; at += FRAME)
			mapping.update(moved, FRAME);
		if (!mapping.ended())
			mapping.update(0, FRAME);
	};
	PadMapping all(old);
	// What's held from before doesn't count until it's let go of.
	all.update(button(3), FRAME);
	all.update(0, FRAME);
	CHECK(all.asked() == PadA && all.steps() == PadOutputCount);
	for (uint32_t i = 0; i < 4; i++)
		press(all, button(i));
	CHECK(all.asked() == PadLB && all.profile().from[PadY] == (PadSource{ FromButton, 3 }));
	press(all, button(0));
	CHECK(all.asked() == PadLB && all.repeated());
	press(all, button(4)), press(all, button(5));
	CHECK(all.asked() == PadLT);
	// Held, it goes back one, and takes nothing.
	press(all, button(9), 2.1f);
	CHECK(all.asked() == PadRB && !all.profile().from[PadRB].kind);
	press(all, button(5));
	// A trigger's button, then its axis too.
	all.update(0, FRAME);
	all.update(button(6), FRAME);
	all.update(button(6) | axis(FromAxis, 4), FRAME);
	all.update(button(6), FRAME);
	all.update(0, FRAME);
	CHECK(all.asked() == PadRT && all.profile().from[PadLT] == (PadSource{ FromAxis, 4 }));
	press(all, axis(FromAxisLower, 2));
	CHECK(all.profile().from[PadRT] == (PadSource{ FromAxisLower, 2 }));
	press(all, button(8)), press(all, button(9));
	for (const uint32_t way : { 1u, 4u, 8u, 2u })
		press(all, uint32_t{ FromHat } << 24 | way << 16);
	CHECK(all.asked() == PadLX && all.profile().from[PadLeft] == (PadSource{ FromHat, 8 }));
	press(all, button(12)); // not a stick
	CHECK(all.asked() == PadLX);
	press(all, axis(FromAxisUpper, 0)), press(all, axis(FromAxisLower, 1));
	CHECK(all.profile().from[PadLX] == (PadSource{ FromAxis, 0 }) && all.profile().from[PadLY] == (PadSource{ FromAxisBack, 1 }));
	// It has nothing else.
	for (int i = 0; i < 60 * 60 && !all.ended(); i++)
		all.update(0, FRAME);
	CHECK(all.ended() && all.good() && !all.profile().from[PadGuide].kind && all.profile().model[3] == 7);

	PadMapping none(old);
	for (int i = 0; i < 60 * 41; i++)
		none.update(0, FRAME);
	CHECK(none.ended() && !none.good());

	// One alone trades with who had it.
	PadMapping one(old, PadA);
	press(one, button(40 + PadB), 3);
	CHECK(one.ended() && one.good() && one.profile().from[PadA].index == 40 + PadB && one.profile().from[PadB].index == 40 + PadA);

	const auto link = std::make_unique<ControllersLink>();
	CHECK(keep_profile(*link, all.profile()) && link->count == 1 && link->changes == 1 && own_profile(*link, 7)->from[PadA].kind == FromButton);
	old.model[3] = 8;
	CHECK(keep_profile(*link, old) && keep_profile(*link, old) && link->count == 2 && profiles_file(*link).size() == 8 + 2 * sizeof(PadProfile));
	drop_profile(*link, 7);
	CHECK(link->count == 1 && !own_profile(*link, 7) && own_profile(*link, 8));
	for (uint8_t i = 9; link->count < CONTROLLER_PROFILES_MAX; i++) {
		old.model[3] = i;
		CHECK(keep_profile(*link, old));
	}
	old.model[2] = 1;
	CHECK(!keep_profile(*link, old) && link->count == CONTROLLER_PROFILES_MAX);
}

static void test_clock()
{
	using namespace x360;
	constexpr uint64_t MARK = 0x0123456789ABCDEF;
	const TimePacket question = time_question(MARK);
	CHECK(question[0] == 0x23 && question[40] == 0x01 && question[47] == 0xEF);
	TimePacket answer = {};
	answer[0] = 0x24;
	answer[1] = 3;
	std::copy(question.begin() + 40, question.end(), answer.begin() + 24);
	const auto put = [&](int64_t unix_time) {
		const auto count = static_cast<uint32_t>(unix_time + 2208988800);
		for (size_t i = 0; i < 4; i++)
			answer[40 + i] = static_cast<uint8_t>(count >> (24 - 8 * i));
	};
	constexpr int64_t NOW = 1798761600, PAST_2036 = 2147483648;
	put(NOW);
	CHECK(read_time(answer, MARK) == NOW);
	CHECK(!read_time(answer, MARK + 1));
	CHECK(!read_time(Bytes(answer).first(47), MARK));
	put(PAST_2036);
	CHECK(read_time(answer, MARK) == PAST_2036);
	put(0); // before this was written, and too far if it were after 2036
	CHECK(!read_time(answer, MARK));
	put(NOW);
	for (const uint8_t bad : { 0xE4, 0x23, 0x00 }) {
		TimePacket other = answer;
		other[0] = bad;
		CHECK(!read_time(other, MARK));
	}
	answer[1] = 0; // it asks to be left alone
	CHECK(!read_time(answer, MARK));
	CHECK(time_zone_name(-180) == "UTC-03:00" && time_zone_posix(-180) == "<UTC>+3:00" && time_zone_posix(330) == "<UTC>-5:30");
	CHECK(is_time_zone(-180) && !is_time_zone(-181));
}

static void test_platforms()
{
	using namespace x360;
	std::vector<uint8_t> xbe(0x400);
	memcpy(xbe.data(), "XBEH", 4);
	xbe[0x106] = 1;                      // loaded at 0x10000
	xbe[0x118] = 0x78, xbe[0x119] = 1, xbe[0x11A] = 1; // the certificate at 0x178
	xbe[0x180] = 0x02, xbe[0x182] = 0x53, xbe[0x183] = 0x4D;
	CHECK(read_xbe_title(xbe) == 0x4D530002u);
	CHECK(!read_xbe_title(Bytes(xbe).first(0x182)));
	xbe[0x11B] = 0x7F; // far outside the file
	CHECK(!read_xbe_title(xbe));
	xbe[0x11B] = 0;
	const fs::path root = fs::temp_directory_path() / "xtreme360-classic";
	fs::remove_all(root);
	fs::create_directories(root / "Old Game");
	std::ofstream(root / "Old Game/default.xbe", std::ios::binary).write(reinterpret_cast<const char *>(xbe.data()), static_cast<std::streamsize>(xbe.size()));
	LibraryRoots roots;
	roots.folders = { root.string() };
	std::vector<Game> games = scan_library(roots);
	CHECK(games.size() == 1 && games[0].kind == GameKind::Classic && games[0].name == "Old Game" && games[0].title_id == 0x4D530002u);
	CHECK(game_items(games[0], "hdd:/", false)[0].to == "hdd:/Games/Old Game");
	CHECK(parse_library(write_library({ games, {} })).games[0].kind == GameKind::Classic);
	fs::remove_all(root);

	const auto add = [&](const char *name, GameKind kind, const char *system) {
		Game game;
		game.name = name;
		game.kind = kind;
		game.system = system;
		games.push_back(std::move(game));
	};
	add("C", GameKind::Rom, "SNES");
	add("D", GameKind::Arcade, "");
	add("E", GameKind::Rom, "NES");
	add("F", GameKind::Folder, "");
	add("G", GameKind::Rom, "SNES");
	std::vector<const Game *> shown;
	for (const Game &game : games)
		shown.push_back(&game);
	const auto counts = group_by_platform(shown);
	std::string order;
	for (const Game *const game : shown)
		order += game->name.back();
	CHECK(counts == std::vector<size_t>({ 2, 1, 1, 2 }) && order == "DFeECG");
	shown.clear();
	CHECK(group_by_platform(shown).empty());
}

// Everything the launcher keeps, with nothing as it comes. With --keep and a folder the files are left there: each version
// that's published leaves its own in tests/kept, and every later one has to read them whole.
static std::map<std::string, std::string> kept_samples()
{
	Settings settings;
	settings.layout = Layout::List;
	settings.size = CoverSize::Large;
	settings.games_shown = GamesShown::Here;
	settings.sort = settings.apps_sort = SortOrder::PlayTime;
	settings.reversed = settings.favorites_first = settings.by_platform = settings.apps_list = settings.files_by_folder = true;
	settings.files_by_name = settings.system_partitions = settings.ftp = settings.auto_update = settings.assistants = settings.hide_private = true;
	settings.show_names = settings.check_updates = settings.set_clock = false;
	settings.sounds = SoundStyle::Off;
	settings.fan = 70;
	settings.large_text = settings.high_contrast = settings.less_motion = settings.safe_colors = settings.kids = true;
	settings.bad_sectors = 12;
	settings.save_backup = true;
	settings.kids_pin = "0123abcd" + std::string(64, 'a');
	settings.home_side = HomeSide::MostPlayed;
	settings.language = "pt-BR";
	settings.news_seen = "0.0.4";
	settings.time_zone = -180;
	settings.covers = { "http://192.168.0.5/covers/", "https://192.168.0.5/{system}/{name}.png" };
	settings.servers = { "http://192.168.0.5:8360/" };
	settings.plugins_on = { "browser", "emulators" };
	Theme theme;
	theme.name = "Night";
	theme.accent = 0x5AA9FF;
	theme.background_top = 0x1A2A3F;
	theme.background_bottom = 0x0C121B;
	theme.surface = 0x1C2736;
	theme.corner_radius = 3;
	theme.shadow = 7;
	theme.transition = 3;
	theme.transition_speed = 2;
	SavedLibrary library;
	library.games = { make_game("hdd:/Games/A/default.xex", 0xFFFFFFFE, 10), make_game("hdd:/Roms/NES/B.nes", 0, 20) };
	library.away = { make_game("usb0:/Games/C/default.xex", 3, 30) };
	library.games[0].kind = GameKind::Arcade;
	library.games[0].favorite = library.games[0].kids = true;
	library.games[0].last_played = 1798743662;
	library.games[0].size_bytes = 7838695424;
	library.games[0].disc = 1;
	library.games[0].disc_count = 2;
	library.games[1].kind = GameKind::Rom;
	library.games[1].system = "NES";
	return { { "settings.json", write_settings(settings) }, { "theme.json", write_theme(theme) }, { "library.json", write_library(library) },
		{ "ftp.json", write_ftp_account({ "player", "12345678" }) } };
}

static std::string rewrite_kept(const std::string &name, const std::string &text)
{
	if (name == "settings.json")
		return write_settings(parse_settings(text));
	if (name == "theme.json")
		return write_theme(parse_theme(text));
	if (name == "library.json")
		return write_library(parse_library(text));
	return write_ftp_account(parse_ftp_account(text).value_or(FtpAccount{}));
}

// Each value of a file: games.layout: "list".
static void flatten(const cJSON *json, const std::string &place, std::map<std::string, std::string> &values)
{
	if ((cJSON_IsObject(json) || cJSON_IsArray(json)) && json->child) {
		int i = 0;
		for (const cJSON *item = json->child; item; item = item->next, i++)
			flatten(item, place + "." + (item->string ? item->string : std::to_string(i)), values);
		return;
	}
	char *const text = cJSON_PrintUnformatted(json);
	values[place] = text ? text : "";
	cJSON_free(text);
}

static std::map<std::string, std::string> values_of(const std::string &text)
{
	std::map<std::string, std::string> values;
	cJSON *const json = cJSON_Parse(text.c_str());
	flatten(json, "", values);
	cJSON_Delete(json);
	values.erase(".version");
	return values;
}

// What each published version left behind, which this one has to understand to the last value.
static void test_published(const std::string &folder)
{
	size_t files = 0;
	for (const auto &version : fs::directory_iterator(folder)) {
		for (const auto &file : fs::directory_iterator(version)) {
			const auto before = values_of(read_text_file(file)), after = values_of(rewrite_kept(file.path().filename().string(), read_text_file(file)));
			for (const auto &[place, value] : before) {
				const auto found = after.find(place);
				if (found != after.end() && found->second == value)
					continue;
				printf("%s%s: %s was lost\n", file.path().c_str(), place.c_str(), value.c_str());
				failures++;
			}
			files++;
		}
	}
	CHECK(files >= 8);
	// A setting that's added has to be in the samples too, other than as it comes.
	const auto samples = kept_samples();
	const auto usual = values_of(write_settings({})), all = values_of(samples.at("settings.json"));
	for (const auto &[place, value] : usual) {
		const auto sample = all.find(place);
		if (sample == all.end() ? all.contains(place + ".0") : sample->second != value)
			continue;
		printf("settings.json%s isn't in kept_samples()\n", place.c_str());
		failures++;
	}
}

static void test_kept_files()
{
	const fs::path root = fs::temp_directory_path() / "xtreme360-kept";
	fs::remove_all(root);
	fs::create_directories(root);
	const std::string path = (root / "settings.json").string();
	const Rewrite rewrite = [](const std::string &text) { return write_settings(parse_settings(text)); };
	const auto settings = [&] { return parse_settings(load_kept(path, 65536).text); };
	CHECK(load_kept(path, 65536).text.empty() && !load_kept(path, 65536).recovered);

	Settings mine = parse_settings(kept_samples().at("settings.json"));
	CHECK(save_kept(path, write_settings(mine), 65536, rewrite) && settings() == mine && !load_kept(path, 65536).recovered);
	const std::string whole = load_file(path, 65536);
	CHECK(load_file(path + ".copy", 65536) == whole);

	// Gone, empty, cut short, or something else: nothing is lost, and the next save puts it right.
	for (const std::string &bad : { std::string(), std::string("\0\0\0\0", 4), whole.substr(0, whole.size() / 2), std::string("[]"), std::string("-") }) {
		if (bad == "-")
			fs::remove(path);
		else
			std::ofstream(path, std::ios::binary) << bad;
		CHECK(load_kept(path, 65536).recovered && settings() == mine);
		mine.reversed = !mine.reversed;
		CHECK(save_kept(path, write_settings(mine), 65536, rewrite) && !load_kept(path, 65536).recovered && settings() == mine);
	}
	CHECK(load_file(path + ".broken", 65536) == "[]");

	// A later version's file, used by this one: what it doesn't know stays, and what the user changes changes.
	std::ofstream(path) << R"({"version":9,"games":{"layout":"wall","size":"large","glow":5},"home":{"side":"recent"},"new":{"a":[1]},"ftp":true,"covers":"http://a/"})";
	mine = settings();
	CHECK(mine.layout == Layout::Showcase && mine.size == CoverSize::Large && mine.covers == std::vector<std::string>{ "http://a/" });
	mine.size = CoverSize::Small;
	mine.covers.clear();
	CHECK(save_kept(path, write_settings(mine), 65536, rewrite));
	auto values = values_of(load_file(path, 65536));
	CHECK(values[".games.layout"] == "\"wall\"" && values[".games.glow"] == "5" && values[".new.a.0"] == "1" && values[".games.size"] == "\"small\"");
	CHECK(!values.contains(".covers") && load_file(path, 65536).contains("\"version\":\t9") && settings() == mine);

	// One before KEPT_VERSION wrote it again without what it didn't know.
	std::ofstream(path) << R"({"games":{"layout":"list"},"ftp":false})";
	values = values_of(load_kept(path, 65536).text);
	CHECK(values[".games.glow"] == "5" && values[".games.layout"] == "\"list\"" && values[".ftp"] == "false");
	mine = settings();
	CHECK(save_kept(path, write_settings(mine), 65536, rewrite) && values_of(load_file(path, 65536))[".games.glow"] == "5");

	// Games: of a kind that came later, with more about them, and two that were in one place.
	const std::string library = (root / "library.json").string();
	std::ofstream(library) << R"({"version":3,"games":[{"kind":"folder","name":"A","path":"a","title_id":1,"stars":4},)"
							  R"({"kind":"cloud","name":"N","path":"n","play_minutes":9},{"kind":"folder","name":"Old","path":"a","title_id":2,"favorite":true,"away":true},)"
							  R"({"kind":"folder","name":"Gone","path":"g"}]})";
	SavedLibrary games = parse_library(load_kept(library, 65536).text);
	CHECK(games.games.size() == 2 && games.away.size() == 1);
	games.games.pop_back();
	games.games[0].play_minutes = 7;
	CHECK(save_kept(library, write_library(games), 65536, [](const std::string &text) { return write_library(parse_library(text)); }));
	values = values_of(load_file(library, 65536));
	CHECK(values[".games.0.stars"] == "4" && values[".games.0.play_minutes"] == "7" && values[".games.1.favorite"] == "true");
	CHECK(values[".games.2.path"] == "\"n\"" && values[".games.2.play_minutes"] == "9" && !values.contains(".games.3.path"));
	fs::remove_all(root);
}

static void test_snapshots()
{
	const fs::path root = fs::temp_directory_path() / "xtreme360-snapshots";
	fs::remove_all(root);
	fs::create_directories(root / "plugins");
	const std::string backup = (root / "backup").string(), path = (root / "theme.json").string(), user = (root / "plugins" / "user-a.bin").string();
	const std::vector<SnapshotFile> files = { { path, "" }, { user, "browser.user-a.bin" }, { (root / "none.json").string(), "" } };
	const auto write_look = [&](int radius) {
		Theme theme;
		theme.corner_radius = radius;
		(void)save_kept(path, write_theme(theme), 65536);
	};
	const auto radius = [&] { return parse_theme(load_kept(path, 65536).text).corner_radius; };
	constexpr int64_t DAY = 86400;
	CHECK(!take_snapshot(backup, files, "1", 0) && snapshot_names(backup).empty());
	write_look(1);
	std::ofstream(user) << "mine";
	CHECK(take_snapshot(backup, files, "1", 100) && snapshot_names(backup).size() == 2);
	write_look(2);
	CHECK(!take_snapshot(backup, files, "1", 100 + DAY - 1)); // not yet
	CHECK(take_snapshot(backup, files, "2", 101));            // another version
	CHECK(!take_snapshot(backup, files, "2", 101 + 5 * DAY)); // nothing new
	for (int day = 1; day <= 4; day++) {
		write_look(10 + day);
		CHECK(take_snapshot(backup, files, "2", 101 + day * DAY));
	}
	CHECK(std::distance(fs::directory_iterator(backup), {}) == 3 && fs::exists(backup + "/6") && !fs::exists(backup + "/3"));
	// The file and its copy are gone, then the newest snapshot is damaged, or was cut short.
	write_look(30);
	for (const int expected : { 14, 13, 12 }) {
		fs::remove(path);
		std::ofstream(path + ".copy") << "{\"corner";
		CHECK(radius() == expected && load_kept(path, 65536).recovered);
		if (expected == 14)
			std::ofstream(backup + "/6/theme.json") << "half";
		else if (expected == 13)
			fs::remove(backup + "/5/theme.json");
	}
	CHECK(from_snapshots(backup, "browser.user-a.bin", 100) == "mine");
	fs::remove(backup + "/6/snapshot.json");
	write_look(31);
	CHECK(take_snapshot(backup, files, "3", 200) && fs::exists(backup + "/6/snapshot.json") && parse_theme(from_snapshots(backup, "theme.json", 65536)).corner_radius == 31);
	fs::remove_all(root);
}

int main(int argc, char **argv)
{
	if (argc == 3 && std::string_view(argv[1]) == "--keep") {
		for (const auto &[name, text] : kept_samples())
			(void)save_file(std::string(argv[2]) + "/" + name, text);
		return 0;
	}
	test_clock();
	test_mapping();
	test_platforms();
	test_half();
	// So that what failed shows even if a later check stops the program.
	(void)setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
	test_settings();
	test_fan();
	test_sounds();
	test_events();
	test_search();
	test_files();
	test_saved_library();
	test_kept_files();
	test_snapshots();
	test_xex();
	test_package();
	test_library();
	test_sort();
	test_library_worker();
	test_bad_memory();
	test_drive_health();
	test_save_backup();
	test_navigation();
	test_qr_code();
	test_plugin_format();
	test_plugin_store();
	test_free_games();
	test_game_server();
	test_speed_history();
	test_shelf();
	test_game_servers();
	test_servers_again();
	test_downloads();
	test_roms();
	test_pad_names();
	test_playtime();
	test_release_notes(fs::path(argv[3]) / "../../docs/releases");
	test_updater();
	test_ftp_account();
	test_theme();
	test_language();
	if (argc > 1)
		test_language_files(argv[1]);
	if (argc > 2)
		test_cover(argv[2]);
	if (argc > 3)
		test_published(argv[3]);
	printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
	return failures ? 1 : 0;
}
