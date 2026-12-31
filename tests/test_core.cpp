// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "core/language.h"
#include "core/library.h"
#include "core/package.h"
#include "core/theme.h"
#include "core/xex.h"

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

	CHECK(text_color_on(0xFFFFFF) == 0x000000 && text_color_on(0x4CCB6C) == 0x000000);
	CHECK(text_color_on(0x000000) == 0xFFFFFF && text_color_on(0x264A94) == 0xFFFFFF);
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

int main(int argc, char **argv)
{
	test_xex();
	test_package();
	test_library();
	test_sort();
	test_theme();
	test_language();
	if (argc > 1)
		test_language_files(argv[1]);
	printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
	return failures ? 1 : 0;
}
