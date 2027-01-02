// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/xbox/console.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <initializer_list>
#include <map>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <utility>

#include "play/network_link.h"
#include "services/updater.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/xam.h"

namespace {

constexpr uint32_t KERNEL_BUILD = 17559;
constexpr uint32_t ORDINAL_RETURN_TO_FIRMWARE = 0x28;
constexpr uint32_t ORDINAL_SEND_SMC_MESSAGE = 0x29;
constexpr uint32_t ORDINAL_SET_SYSTEM_TIME = 0xF9;
constexpr uint32_t ORDINAL_USER_LOGON = 0x20B;
constexpr uint32_t ORDINAL_PROFILE_CREATE_ENUMERATOR = 0x231;
constexpr uint32_t ORDINAL_PROFILE_ENUMERATE = 0x232;
constexpr uint32_t ORDINAL_ENUMERATE = 0x250;
constexpr uint32_t ORDINAL_TITLES_PLAYED_CREATE_ENUMERATOR = 0x2F3;
constexpr uint32_t ORDINAL_GET_CONSOLE_ID = 0x246;
constexpr uint32_t ORDINAL_XEX_LOAD_IMAGE = 0x199;
constexpr uint32_t ORDINAL_CONTENT_OPEN_FILE = 0x269;
constexpr uint32_t ORDINAL_INPUT_CAPABILITIES_EX = 0x2AD;
constexpr uint32_t ORDINAL_CALL_DPC = 0x376;

constexpr char PACKAGE_LINK[] = "\\??\\xtpack:";
constexpr char PACKAGE_DRIVE[] = "xtgame";

std::string text(const char *format, unsigned value)
{
	char buffer[96];
	snprintf(buffer, sizeof buffer, format, value);
	return buffer;
}

// Looked up at run time: under Aurora a title that imports XexLoadImage doesn't start, and a missing export here is an
// error to show rather than a title that doesn't load.
template <typename Call> Call find_export(const char *module_name, uint32_t ordinal)
{
	HANDLE module = 0;
	void *address = nullptr;
	if (XexGetModuleHandle(module_name, &module) != 0
		|| !NT_SUCCESS(XexGetProcedureAddress(module, ordinal, &address)) || !address) {
		xsdk_log_write("console: %s has no export 0x%X", module_name, static_cast<unsigned>(ordinal));
		return nullptr;
	}
	return reinterpret_cast<Call>(address);
}

ANSI_STRING ansi(const char *string)
{
	ANSI_STRING result = {};
	result.length = static_cast<uint16_t>(strlen(string));
	result.maximum_length = static_cast<uint16_t>(result.length + 1);
	result.pointer = string;
	return result;
}

// The running thread's process type, a byte of the kernel's thread object (xsdk's tests/exfat_load.c).
volatile uint8_t *process_type()
{
	uint32_t region;
	__asm__ volatile("mr %0, 13" : "=r"(region));
	const uint32_t thread = *reinterpret_cast<volatile uint32_t *>(region + 0x100);
	return reinterpret_cast<volatile uint8_t *>(thread + 0x73);
}

// Asks the chip that looks after the console's fans, tray and lights. False if this kernel has no way to.
bool ask_smc(uint8_t question, uint8_t (&reply)[16])
{
	using SendMessage = void (*)(const void *request, void *reply);
	static const auto send = find_export<SendMessage>("xboxkrnl.exe", ORDINAL_SEND_SMC_MESSAGE);
	if (!send)
		return false;
	alignas(16) const uint8_t request[16] = { question };
	send(request, reply);
	return true;
}

NTSTATUS open_root(const char *root, HANDLE &handle)
{
	constexpr uint32_t CASE_INSENSITIVE = 0x40;
	const ANSI_STRING name = ansi(root);
	OBJECT_ATTRIBUTES attributes = {};
	attributes.name = &name;
	attributes.attributes = CASE_INSENSITIVE;
	IO_STATUS_BLOCK io_status;
	return NtCreateFile(&handle, GENERIC_READ | SYNCHRONIZE, &attributes, &io_status, nullptr, FILE_ATTRIBUTE_NORMAL,
		FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT);
}

} // namespace

std::optional<Temperatures> read_temperatures()
{
	constexpr uint8_t TEMPERATURES = 0x07;
	alignas(16) uint8_t reply[16] = {};
	if (!ask_smc(TEMPERATURES, reply))
		return std::nullopt;
	float values[4];
	for (int i = 0; i < 4; i++) {
		// Little-endian, in 1/256 of a degree, after the reply's first byte.
		values[i] = static_cast<float>(reply[i * 2 + 1] | reply[i * 2 + 2] << 8) / 256.0f;
		if (values[i] < 5.0f || values[i] > 120.0f)
			return std::nullopt;
	}
	return Temperatures{ values[0], values[1], values[2], values[3] };
}

void set_fan(int percent)
{
	constexpr uint8_t PROCESSOR_FAN = 0x94, GRAPHICS_FAN = 0x89, AUTOMATIC = 0x7F, MANUAL = 0x80;
	constexpr int LEAST = 45; // under it a fan may not turn
	const uint8_t speed = percent < LEAST ? AUTOMATIC : static_cast<uint8_t>(std::min(percent, 100) | MANUAL);
	using SendMessage = void (*)(const void *request, void *reply);
	static const auto send = find_export<SendMessage>("xboxkrnl.exe", ORDINAL_SEND_SMC_MESSAGE);
	if (!send)
		return;
	for (const uint8_t fan : { PROCESSOR_FAN, GRAPHICS_FAN }) {
		alignas(16) const uint8_t request[16] = { fan, speed };
		send(request, nullptr);
	}
	xsdk_log_write("fan: %d%%", percent);
}

Disc read_disc()
{
	constexpr uint8_t TRAY = 0x0A, TRAY_OPEN = 0x60, TRAY_OPENING = 0x63, TRAY_CLOSING = 0x64;
	constexpr auto NO_MEDIA = static_cast<NTSTATUS>(0xC0000013), NOT_READY = static_cast<NTSTATUS>(0xC00000A3);
	constexpr int LOOKS = 10; // the drive says there's nothing while it still spins a disc up
	static Disc disc = Disc::Unknown;
	static uint8_t tray = 0;
	static int looks = LOOKS;
	alignas(16) uint8_t reply[16] = {};
	if (!ask_smc(TRAY, reply))
		return Disc::Unknown;
	if (std::exchange(tray, reply[1]) != reply[1]) {
		xsdk_log_write("disc: tray 0x%02X", tray);
		looks = LOOKS;
	}
	if (tray == TRAY_OPEN || tray == TRAY_OPENING || tray == TRAY_CLOSING)
		return disc = Disc::Open;
	if (!looks)
		return disc;
	HANDLE handle = 0;
	const NTSTATUS opened = open_root("\\Device\\Cdrom0\\", handle);
	if (NT_SUCCESS(opened))
		(void)NtClose(handle);
	// One that the console doesn't read is a disc too.
	const Disc now = opened == NO_MEDIA || opened == NOT_READY ? Disc::None : Disc::Inside;
	looks = now == Disc::Inside ? 0 : looks - 1;
	if (now != disc)
		xsdk_log_write("disc: 0x%08X", static_cast<unsigned>(opened));
	return disc = now;
}

std::optional<Space> read_space(const char *root, bool *unreadable)
{
	constexpr auto UNRECOGNIZED_VOLUME = static_cast<NTSTATUS>(0xC000014F);
	HANDLE handle = 0;
	const NTSTATUS opened = open_root(root, handle);
	if (unreadable) {
		*unreadable = opened == UNRECOGNIZED_VOLUME;
		static std::map<std::string, NTSTATUS> last;
		if (const auto [at, is_new] = last.try_emplace(root, opened); is_new || std::exchange(at->second, opened) != opened)
			xsdk_log_write("drive: %s: 0x%08X", root, static_cast<unsigned>(opened));
	}
	if (!NT_SUCCESS(opened))
		return std::nullopt;
	IO_STATUS_BLOCK io_status;
	FILE_FS_SIZE_INFORMATION size = {};
	const NTSTATUS status = NtQueryVolumeInformationFile(handle, &io_status, &size, sizeof size, FILE_FS_SIZE_INFORMATION_CLASS);
	(void)NtClose(handle);
	if (!NT_SUCCESS(status))
		return std::nullopt;
	const uint64_t unit = uint64_t{ size.sectors_per_allocation_unit } * size.bytes_per_sector;
	return Space{ unit * size.total_allocation_units, unit * size.available_allocation_units };
}

namespace {

// Names the first of the devices that's there, for the file calls.
bool mount(const char *link_name, std::initializer_list<const char *> devices)
{
	const ANSI_STRING link = ansi(link_name);
	for (const char *const device : devices) {
		const ANSI_STRING target = ansi(device);
		(void)ObDeleteSymbolicLink(&link);
		if (NT_SUCCESS(ObCreateSymbolicLink(&link, &target)) && read_space((std::string(link_name) + "\\").c_str()))
			return true;
	}
	(void)ObDeleteSymbolicLink(&link);
	return false;
}

} // namespace

bool mount_internal_memory()
{
	return mount("\\??\\xtmu:", { "\\Device\\BuiltInMuMmc\\Storage", "\\Device\\BuiltInMuUsb\\Storage", "\\Device\\BuiltInMuSfc" });
}

bool mount_system_partition() { return mount("\\??\\xtflash:", { "\\Device\\Flash" }); }

std::string own_folder()
{
	const std::string image = ExLoadedImageName ? ExLoadedImageName : "";
	const size_t slash = image.rfind('\\');
	return slash == std::string::npos ? std::string() : image.substr(0, slash);
}

std::string network_path(const std::string &path)
{
	std::string device = std::string(XTREMENET_DEVICE) + "\\" + path;
	std::replace(device.begin(), device.end(), '/', '\\');
	return device;
}

std::string launch_xex(const std::string &path, bool return_here)
{
	const std::string back = return_here && ExLoadedImageName ? ExLoadedImageName : "";
	xsdk_log_write("console: launching %s", path.c_str());
	(void)xsdk_launch(path.c_str(), back.c_str(), back.empty() ? 0 : back.size() + 1);
	return text("xsdk_launch falhou: errno %u", static_cast<unsigned>(errno));
}

std::string launch_plugin(const std::string &path, const std::string &data)
{
	xsdk_log_write("console: launching %s", path.c_str());
	(void)xsdk_launch(path.c_str(), data.c_str(), data.size() + 1);
	return text("xsdk_launch falhou: errno %u", static_cast<unsigned>(errno));
}

std::string launch_package(const std::string &path, bool return_here)
{
	using OpenFile = uint32_t (*)(uint32_t user, const char *drive, const char *file, uint32_t flags, uint32_t *disposition,
		uint32_t *license, void *overlapped);
	constexpr uint32_t ANY_USER = 0xFE;
	constexpr uint32_t OPEN_FLAGS = 0x4000043;
	static const auto open_file = find_export<OpenFile>("xam.xex", ORDINAL_CONTENT_OPEN_FILE);
	if (!open_file)
		return "XamContentOpenFile não encontrada";

	const char *device = nullptr;
	for (const auto &[drive, target] : { std::pair{ "hdd:/", "\\Device\\Harddisk0\\Partition1" }, { "usb:/", "\\Device\\Mass0" }, { "usb0:/", "\\Device\\Mass0" },
			 { "usb1:/", "\\Device\\Mass1" }, { "usb2:/", "\\Device\\Mass2" }, { "net:/", XTREMENET_DEVICE } }) {
		if (path.starts_with(drive))
			device = target;
	}
	if (!device)
		return "unidade desconhecida";
	const ANSI_STRING link = ansi(PACKAGE_LINK);
	const ANSI_STRING target = ansi(device);
	(void)ObDeleteSymbolicLink(&link);
	const NTSTATUS linked = ObCreateSymbolicLink(&link, &target);
	if (!NT_SUCCESS(linked))
		return text("ObCreateSymbolicLink falhou: 0x%08X", static_cast<unsigned>(linked));

	std::string file = std::string(PACKAGE_LINK) + "\\" + path.substr(path.find('/') + 1);
	for (char &c : file) {
		if (c == '/')
			c = '\\';
	}
	const uint32_t opened = open_file(ANY_USER, PACKAGE_DRIVE, file.c_str(), OPEN_FLAGS, nullptr, nullptr, nullptr);
	xsdk_log_write("console: XamContentOpenFile(%s): 0x%08X", file.c_str(), static_cast<unsigned>(opened));
	if (opened != 0)
		return text("XamContentOpenFile falhou: 0x%08X", static_cast<unsigned>(opened));

	const std::string xex = std::string(PACKAGE_DRIVE) + ":/default.xex";
	struct stat info;
	if (stat(xex.c_str(), &info) != 0)
		return "o pacote abriu, mas sem default.xex";
	return launch_xex(xex, return_here);
}

std::vector<Profile> list_profiles()
{
	using CreateEnumerator = uint32_t (*)(uint32_t flags, HANDLE *enumerator);
	using Enumerate = uint32_t (*)(HANDLE enumerator, uint32_t flags, void *result, void *overlapped);
	constexpr size_t PROFILES_MAX = 32;
	static const auto create = find_export<CreateEnumerator>("xam.xex", ORDINAL_PROFILE_CREATE_ENUMERATOR);
	static const auto enumerate = find_export<Enumerate>("xam.xex", ORDINAL_PROFILE_ENUMERATE);
	std::vector<Profile> profiles;
	HANDLE enumerator = 0;
	if (!create || !enumerate || create(0, &enumerator) != ERROR_SUCCESS)
		return profiles;
	// The profile's id, then its account and device, which don't matter here. More room than it needs, in case.
	alignas(16) uint8_t result[1024];
	while (profiles.size() < PROFILES_MAX) {
		memset(result, 0, sizeof result);
		if (enumerate(enumerator, 0, result, nullptr) != ERROR_SUCCESS)
			break;
		Profile profile = {};
		memcpy(&profile.id, result, sizeof profile.id);
		profiles.push_back(profile);
	}
	(void)NtClose(enumerator);
	return profiles;
}

bool sign_in(uint64_t profile, uint32_t user)
{
	using Logon = uint32_t (*)(const uint64_t *profiles, uint32_t flags, void *overlapped);
	constexpr uint32_t ADD = 0x4, NO_DIALOG = 0x20, ALLOW_MESSAGE = 0x400;
	constexpr uint32_t USERS = 4;
	static const auto logon = find_export<Logon>("xam.xex", ORDINAL_USER_LOGON);
	uint64_t profiles[USERS] = {}; // no one on the others
	profiles[user % USERS] = profile;
	const uint32_t result = logon ? logon(profiles, ADD | NO_DIALOG | ALLOW_MESSAGE, nullptr) : ~0u;
	xsdk_log_write("profile: signing in gave 0x%08X", static_cast<unsigned>(result));
	return result == ERROR_SUCCESS;
}

std::optional<Profile> signed_in()
{
	constexpr uint32_t USERS = 4, ANY_KIND = 3;
	for (uint32_t user = 0; user < USERS; user++) {
		char name[32] = {};
		Profile profile = {};
		if (XamUserGetSigninState(user) == 0 || XamUserGetXUID(user, ANY_KIND, &profile.id) != ERROR_SUCCESS)
			continue;
		if (XamUserGetName(user, name, 16) == ERROR_SUCCESS)
			profile.name = name;
		profile.user = user;
		return profile;
	}
	return std::nullopt;
}

std::vector<PlayedTitle> played_titles(uint32_t user)
{
	// Both as Xenia's xam_user.cc and xam_enum.cc have them.
	using CreateEnumerator = uint32_t (*)(uint32_t title, uint32_t user, uint64_t profile, uint32_t from, uint32_t count, uint32_t *bytes, HANDLE *enumerator);
	using Enumerate = uint32_t (*)(HANDLE enumerator, uint32_t flags, void *buffer, uint32_t bytes, uint32_t *count, void *overlapped);
	constexpr uint32_t AT_ONCE = 16, TITLES_MAX = 2000, ENTRY_LEAST = 12;
	static const auto create = find_export<CreateEnumerator>("xam.xex", ORDINAL_TITLES_PLAYED_CREATE_ENUMERATOR);
	static const auto enumerate = find_export<Enumerate>("xam.xex", ORDINAL_ENUMERATE);
	std::vector<PlayedTitle> titles;
	uint32_t bytes = 0;
	HANDLE enumerator = 0;
	const uint32_t created = create && enumerate ? create(0, user, 0, 0, AT_ONCE, &bytes, &enumerator) : ~0u;
	if (created != ERROR_SUCCESS || bytes / AT_ONCE < ENTRY_LEAST) {
		xsdk_log_write("profile: listing what it played gave 0x%08X, %u bytes", static_cast<unsigned>(created), static_cast<unsigned>(bytes));
		if (created == ERROR_SUCCESS)
			(void)NtClose(enumerator);
		return titles;
	}
	// In words, as the entries hold some.
	std::vector<uint64_t> buffer((bytes + 7) / 8);
	const auto *const data = reinterpret_cast<const uint8_t *>(buffer.data());
	const size_t entry = bytes / AT_ONCE;
	uint32_t count = 0, result = ERROR_SUCCESS;
	while (titles.size() < TITLES_MAX) {
		count = 0;
		result = enumerate(enumerator, 0, buffer.data(), bytes, &count, nullptr);
		if (result != ERROR_SUCCESS || count == 0)
			break;
		for (uint32_t i = 0; i < std::min(count, AT_ONCE); i++) {
			// The title's ID, how many achievements it has and how many of them the profile has.
			PlayedTitle title;
			memcpy(&title, data + i * entry, sizeof title);
			if (title.id && title.achievements && title.unlocked <= title.achievements)
				titles.push_back(title);
		}
	}
	(void)NtClose(enumerator);
	xsdk_log_write("profile: %u titles with achievements, and the list ended with 0x%08X", static_cast<unsigned>(titles.size()), static_cast<unsigned>(result));
	return titles;
}

bool put_pad_first(uint32_t user)
{
	// What XamDeviceRemap runs, found by reading XAM in memory: the function itself refuses when a place is empty, as the first is
	// once its controller is turned off.
	using Remap = void (*)(void *dpc, void *context, const uint32_t *from, void *nothing);
	using CallDpc = void (*)(Remap routine, void *context, uint32_t processor, const uint32_t *from, void *nothing);
	constexpr uintptr_t REMAP = 0x816DA550;
	constexpr uint32_t REMAP_START[] = { 0x7D8802A6, 0x48052E61, 0x9421FE60, 0x3D6081A8 };
	constexpr uint32_t PROCESSOR = 2, USERS = 4;
	static const auto call = find_export<CallDpc>("xboxkrnl.exe", ORDINAL_CALL_DPC);
	if (user == 0 || user >= USERS)
		return user == 0;
	const auto *const start = reinterpret_cast<const uint32_t *>(REMAP);
	if (!call || !MmIsAddressValid(reinterpret_cast<void *>(REMAP)) || !std::equal(std::begin(REMAP_START), std::end(REMAP_START), start))
		return false;
	// Each place's new controller, by its old place.
	static uint32_t from[USERS];
	for (uint32_t i = 0; i < USERS; i++)
		from[i] = i;
	std::swap(from[0], from[user]);
	call(reinterpret_cast<Remap>(REMAP), nullptr, PROCESSOR, from, nullptr);
	return true;
}

extern "C" HANDLE xsdk_file_handle(int fd); // xsdk's own, in its src/file_private.h

std::optional<std::vector<x360::FileEntry>> list_hard_drive(const std::string &folder)
{
	constexpr size_t NAME_MOST = 256;
	constexpr auto NO_MORE = static_cast<NTSTATUS>(0x80000006), NO_SUCH = static_cast<NTSTATUS>(0xC000000F);
	static const ANSI_STRING ALL = ansi("*");
	if (!folder.starts_with("hdd:/"))
		return std::nullopt;
	std::vector<x360::FileEntry> entries;
	DIR *const directory = opendir(folder.c_str());
	if (!directory)
		return entries;
	const HANDLE handle = xsdk_file_handle(dirfd(directory));
	uint64_t buffer[(sizeof(FILE_DIRECTORY_INFORMATION) + NAME_MOST + 7) / 8];
	bool first = true, whole = false;
	while (handle) {
		memset(buffer, 0, sizeof buffer);
		IO_STATUS_BLOCK io;
		const NTSTATUS status = NtQueryDirectoryFile(handle, 0, nullptr, nullptr, &io, reinterpret_cast<FILE_DIRECTORY_INFORMATION *>(buffer), sizeof buffer,
			first ? &ALL : nullptr, first);
		first = false;
		if (!NT_SUCCESS(status)) {
			whole = status == NO_MORE || status == NO_SUCH;
			break;
		}
		for (size_t at = 0;;) {
			const auto *const one = reinterpret_cast<const FILE_DIRECTORY_INFORMATION *>(reinterpret_cast<const char *>(buffer) + at);
			if (at + sizeof *one + one->file_name_length > sizeof buffer)
				break;
			const std::string name(one->file_name, one->file_name_length);
			const bool inside = one->attributes & FILE_ATTRIBUTE_DIRECTORY;
			if (!name.empty() && name != "." && name != "..")
				entries.push_back({ name, inside, inside ? 0 : one->end_of_file });
			if (!one->next_entry_offset)
				break;
			at += one->next_entry_offset;
		}
	}
	(void)closedir(directory);
	return whole ? std::optional(std::move(entries)) : std::nullopt;
}

void leave_to_firmware(Firmware action)
{
	using ReturnToFirmware = void (*)(uint32_t routine);
	constexpr uint32_t REBOOT = 1, POWER_DOWN = 5;
	const auto leave = find_export<ReturnToFirmware>("xboxkrnl.exe", ORDINAL_RETURN_TO_FIRMWARE);
	if (leave)
		leave(action == Firmware::Restart ? REBOOT : POWER_DOWN);
}

void set_system_time(int64_t seconds)
{
	using SetSystemTime = NTSTATUS (*)(const int64_t *time, int64_t *before);
	static const auto set = find_export<SetSystemTime>("xboxkrnl.exe", ORDINAL_SET_SYSTEM_TIME);
	// In the kernel's units of 100 ns since 1601.
	constexpr int64_t UNITS = 10'000'000, FROM_1601_TO_1970 = 11644473600;
	const int64_t wanted = (seconds + FROM_1601_TO_1970) * UNITS;
	int64_t before = 0;
	const NTSTATUS result = set ? set(&wanted, &before) : -1;
	xsdk_log_write("clock: 0x%08X, %lld s ahead of before", static_cast<unsigned>(result), static_cast<long long>((wanted - before) / UNITS));
}

std::string launch_original_menu() { return launch_xex("\\Device\\Flash\\dash.xex"); }

std::optional<uint32_t> identify_pad(uint32_t user)
{
	using GetCapabilities = uint32_t (*)(uint32_t one, uint32_t user, uint32_t flags, void *capabilities);
	static const auto get = find_export<GetCapabilities>("xam.xex", ORDINAL_INPUT_CAPABILITIES_EX);
	// XINPUT_CAPABILITIES_EX, with room for more than is known to be filled.
	constexpr size_t MODEL = 5;
	uint32_t words[32] = {};
	if (!get || get(1, user, 0, words) != ERROR_SUCCESS)
		return std::nullopt;
	return words[MODEL];
}

std::optional<Memory> read_memory()
{
	MM_QUERY_STATISTICS_RESULT statistics = {};
	statistics.size = sizeof statistics;
	if (!NT_SUCCESS(MmQueryStatistics(&statistics)))
		return std::nullopt;
	constexpr uint64_t PAGE = 4096;
	const uint64_t total = statistics.total_physical_pages * PAGE;
	const uint64_t free = uint64_t{ statistics.title.available_pages } * PAGE;
	return Memory{ total, total - std::min(total, free) };
}

std::string load_plugin(const char *file_name, const char *device_path)
{
	using LoadImage = NTSTATUS (*)(const char *path, uint32_t type, uint32_t version, HANDLE *module);
	constexpr uint32_t SYSTEM_DLL = 8;
	constexpr uint8_t PROCESS_SYSTEM = 2;
	// The thread object's layout is this kernel's.
	if (XboxKrnlVersion->build != KERNEL_BUILD)
		return text("kernel %u não suportado", XboxKrnlVersion->build);
	HANDLE module = 0;
	if (XexGetModuleHandle(file_name, &module) == 0)
		return "já estava carregado";
	const auto load_image = find_export<LoadImage>("xboxkrnl.exe", ORDINAL_XEX_LOAD_IMAGE);
	if (!load_image)
		return "XexLoadImage não encontrada";
	volatile uint8_t *const type = process_type();
	const uint8_t old_type = *type;
	*type = PROCESS_SYSTEM;
	const NTSTATUS status = load_image(device_path, SYSTEM_DLL, 0, &module);
	*type = old_type;
	xsdk_log_write("console: XexLoadImage(%s): 0x%08X", device_path, static_cast<unsigned>(status));
	return NT_SUCCESS(status) ? std::string() : text("XexLoadImage falhou: 0x%08X", static_cast<unsigned>(status));
}

static std::string mark_of(const std::string &text)
{
	constexpr size_t DIGITS = 16;
	std::string mark = x360::sha256(text).substr(0, DIGITS);
	std::transform(mark.begin(), mark.end(), mark.begin(), [](char c) { return c >= 'a' ? static_cast<char>(c - 'a' + 'A') : c; });
	return mark;
}

std::string drive_mark(const std::string &console, uint64_t bytes) { return mark_of(console + " drive " + std::to_string(bytes)); }

std::string console_mark()
{
	// Five bytes, and then the same as twelve digits.
	using GetConsoleId = NTSTATUS (*)(uint8_t *id, char *digits);
	constexpr size_t ID_BYTES = 5;
	static const auto get = find_export<GetConsoleId>("xboxkrnl.exe", ORDINAL_GET_CONSOLE_ID);
	uint8_t id[16] = {};
	const NTSTATUS status = get ? get(id, nullptr) : -1;
	if (!NT_SUCCESS(status) || std::all_of(id, id + ID_BYTES, [](uint8_t byte) { return byte == 0; })) {
		xsdk_log_write("console: its ID: 0x%08X", static_cast<unsigned>(status));
		return "";
	}
	return mark_of("xtreme360 saves of " + std::string(reinterpret_cast<const char *>(id), ID_BYTES));
}
