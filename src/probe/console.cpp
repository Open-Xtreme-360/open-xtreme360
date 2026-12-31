// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe/console.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <sys/statvfs.h>

#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/xam.h"

namespace {

constexpr uint32_t KERNEL_BUILD = 17559;
constexpr uint32_t ORDINAL_SEND_SMC_MESSAGE = 0x29;
constexpr uint32_t ORDINAL_XEX_LOAD_IMAGE = 0x199;
constexpr uint32_t ORDINAL_CONTENT_OPEN_FILE = 0x269;

constexpr char HDD_DEVICE[] = "\\Device\\Harddisk0\\Partition1";
constexpr char HDD_LINK[] = "\\??\\xthdd:";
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
		xsdk_log_write("probe: %s has no export 0x%X", module_name, static_cast<unsigned>(ordinal));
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

} // namespace

std::optional<Temperatures> read_temperatures()
{
	using SendMessage = void (*)(const void *request, void *reply);
	constexpr uint8_t REQUEST_TEMPERATURES = 0x07;
	static const auto send = find_export<SendMessage>("xboxkrnl.exe", ORDINAL_SEND_SMC_MESSAGE);
	if (!send)
		return std::nullopt;
	alignas(16) uint8_t request[16] = { REQUEST_TEMPERATURES };
	alignas(16) uint8_t reply[16] = {};
	send(request, reply);
	float values[4];
	for (int i = 0; i < 4; i++) {
		// Little-endian, in 1/256 of a degree, after the reply's first byte.
		values[i] = static_cast<float>(reply[i * 2 + 1] | reply[i * 2 + 2] << 8) / 256.0f;
		if (values[i] < 5.0f || values[i] > 120.0f)
			return std::nullopt;
	}
	return Temperatures{ values[0], values[1], values[2], values[3] };
}

std::vector<Storage> list_storage()
{
	constexpr struct {
		const char *name, *device;
	} DEVICES[] = {
		{ "HD", "\\Device\\Harddisk0\\Partition1" },
		{ "Interna (FlashMu)", "\\Device\\BuiltInMuSfc" },
		{ "Interna (IntMu)", "\\Device\\BuiltInMuUsb\\Storage" },
		{ "Interna (MmcMu)", "\\Device\\BuiltInMuMmc\\Storage" },
		{ "USB 1", "\\Device\\Mass0" },
		{ "USB 2", "\\Device\\Mass1" },
		{ "USB 3", "\\Device\\Mass2" },
	};
	std::vector<Storage> found;
	for (const auto &[name, device] : DEVICES) {
		// A device's root opens only through a drive or with its closing backslash, so each gets a drive for the call.
		const ANSI_STRING link = ansi("\\??\\xtdrive:");
		const ANSI_STRING target = ansi(device);
		(void)ObDeleteSymbolicLink(&link);
		if (!NT_SUCCESS(ObCreateSymbolicLink(&link, &target)))
			continue;
		struct statvfs info;
		if (statvfs("xtdrive:/", &info) == 0) {
			const uint64_t unit = info.f_frsize;
			found.push_back({ name, device, unit * info.f_blocks, unit * info.f_bavail });
			xsdk_log_write("probe: storage %s, %s: %u of %u MB free", name, device,
				static_cast<unsigned>(found.back().free_bytes >> 20), static_cast<unsigned>(found.back().total_bytes >> 20));
		}
		(void)ObDeleteSymbolicLink(&link);
	}
	return found;
}

bool mount_internal_memory()
{
	const ANSI_STRING link = ansi("\\??\\xtmu:");
	for (const char *const device : { "\\Device\\BuiltInMuMmc\\Storage", "\\Device\\BuiltInMuUsb\\Storage", "\\Device\\BuiltInMuSfc" }) {
		const ANSI_STRING target = ansi(device);
		(void)ObDeleteSymbolicLink(&link);
		struct statvfs info;
		if (NT_SUCCESS(ObCreateSymbolicLink(&link, &target)) && statvfs("xtmu:/", &info) == 0)
			return true;
	}
	(void)ObDeleteSymbolicLink(&link);
	return false;
}

std::string own_folder()
{
	const std::string image = ExLoadedImageName ? ExLoadedImageName : "";
	const size_t slash = image.rfind('\\');
	return slash == std::string::npos ? std::string() : image.substr(0, slash);
}

std::string launch_xex(const std::string &path, bool return_here)
{
	const std::string back = return_here && ExLoadedImageName ? ExLoadedImageName : "";
	xsdk_log_write("probe: launching %s", path.c_str());
	(void)xsdk_launch(path.c_str(), back.c_str(), back.empty() ? 0 : back.size() + 1);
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

	constexpr std::string_view HDD = "hdd:/";
	if (!path.starts_with(HDD))
		return "por enquanto, só pacotes no HD";
	const ANSI_STRING link = ansi(HDD_LINK);
	const ANSI_STRING target = ansi(HDD_DEVICE);
	(void)ObDeleteSymbolicLink(&link);
	const NTSTATUS linked = ObCreateSymbolicLink(&link, &target);
	if (!NT_SUCCESS(linked))
		return text("ObCreateSymbolicLink falhou: 0x%08X", static_cast<unsigned>(linked));

	std::string file = std::string(HDD_LINK) + "\\" + path.substr(HDD.size());
	for (char &c : file) {
		if (c == '/')
			c = '\\';
	}
	const uint32_t opened = open_file(ANY_USER, PACKAGE_DRIVE, file.c_str(), OPEN_FLAGS, nullptr, nullptr, nullptr);
	xsdk_log_write("probe: XamContentOpenFile(%s): 0x%08X", file.c_str(), static_cast<unsigned>(opened));
	if (opened != 0)
		return text("XamContentOpenFile falhou: 0x%08X", static_cast<unsigned>(opened));

	const std::string xex = std::string(PACKAGE_DRIVE) + ":/default.xex";
	struct stat info;
	if (stat(xex.c_str(), &info) != 0)
		return "o pacote abriu, mas sem default.xex";
	return launch_xex(xex, return_here);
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
	xsdk_log_write("probe: XexLoadImage(%s): 0x%08X", device_path, static_cast<unsigned>(status));
	return NT_SUCCESS(status) ? std::string() : text("XexLoadImage falhou: 0x%08X", static_cast<unsigned>(status));
}
