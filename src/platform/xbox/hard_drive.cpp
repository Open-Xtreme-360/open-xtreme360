// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/xbox/hard_drive.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "xsdk/kernel.h"
#include "xsdk/log.h"

namespace {

// As the first Xbox's driver has it, found in this kernel too by reading it in memory: 0x8009E740, which the hard drive's driver
// gets to from its queue. So a command waits its turn among the reads and writes.
constexpr uint32_t IOCTL_IDE_PASS_THROUGH = 0x4D028;
constexpr uint32_t KERNEL_BUILD = 17559;
constexpr uintptr_t HANDLER = 0x8009E794, HARD_DRIVES_DRIVER = 0x80042DC0;
constexpr uint32_t HANDLER_START[] = { 0x3D200004, 0x816A0010, 0x6129D028, 0x7F0B4840 };

struct AtaPassThrough {
	uint8_t features, count, sector, cylinder_low, cylinder_high, head, command;
	uint8_t writes; // whether data goes to the drive
	uint32_t bytes;
	void *data;
};
static_assert(sizeof(AtaPassThrough) == 16);

constexpr uint8_t ATA_IDENTIFY = 0xEC, ATA_SMART = 0xB0;
constexpr uint8_t SMART_READ_DATA = 0xD0, SMART_READ_THRESHOLDS = 0xD1, SMART_RETURN_STATUS = 0xDA;
constexpr uint8_t SMART_LOW = 0x4F, SMART_HIGH = 0xC2, SMART_FAILS_LOW = 0xF4, SMART_FAILS_HIGH = 0x2C;

class HardDrive {
public:
	HardDrive()
	{
		constexpr char path[] = "\\Device\\Harddisk0\\PhysicalDisk";
		ANSI_STRING name = {};
		name.length = static_cast<uint16_t>(strlen(path));
		name.maximum_length = static_cast<uint16_t>(name.length + 1);
		name.pointer = path;
		if (!NT_SUCCESS(ObReferenceObjectByName(&name, 0, IoDeviceObjectType, nullptr, &device_)))
			device_ = 0;
		buffer_ = static_cast<char *>(MmAllocatePhysicalMemoryEx(0, 4096, PAGE_READWRITE, 0, UINT32_MAX, 0));
	}
	~HardDrive()
	{
		if (device_)
			(void)ObDereferenceObject(device_);
		if (buffer_)
			MmFreePhysicalMemory(0, buffer_);
	}
	HardDrive(const HardDrive &) = delete;
	HardDrive &operator=(const HardDrive &) = delete;

	// Its driver is at 8 of a device object (kernel_seam.md), and no other takes these commands the same way.
	bool ready() const { return device_ && buffer_ && *reinterpret_cast<const uint32_t *>(static_cast<uintptr_t>(device_) + 8) == HARD_DRIVES_DRIVER; }
	// A sector of an answer, or an empty text.
	std::string read(uint8_t command, uint8_t feature)
	{
		memset(buffer_, 0, x360::SMART_BYTES);
		return send(command, feature, x360::SMART_BYTES) ? std::string(buffer_, x360::SMART_BYTES) : std::string();
	}
	bool send(uint8_t command, uint8_t feature, uint32_t bytes)
	{
		constexpr uint8_t STATUS_ERROR = 0x01;
		const bool smart = command == ATA_SMART;
		// Not on the stack: an interrupt, on whatever processor, fills both in.
		auto *const shared = reinterpret_cast<AtaPassThrough *>(buffer_ + x360::SMART_BYTES * 2);
		*shared = { feature, static_cast<uint8_t>(bytes ? 1 : 0), 0, smart ? SMART_LOW : uint8_t{ 0 }, smart ? SMART_HIGH : uint8_t{ 0 }, 0xA0, command, 0, bytes, bytes ? buffer_ : nullptr };
		uint32_t returned = 0;
		// It wants the same place for what goes and for what comes.
		status = IoSynchronousDeviceIoControlRequest(IOCTL_IDE_PASS_THROUGH, device_, shared, sizeof *shared, shared, sizeof *shared, &returned);
		ata = *shared;
		return NT_SUCCESS(status) && !(ata.command & STATUS_ERROR);
	}

	AtaPassThrough ata = {}; // the drive's registers, after a command
	NTSTATUS status = 0;

private:
	uint32_t device_ = 0;
	char *buffer_ = nullptr;
};

} // namespace

std::optional<x360::DriveHealth> read_drive_health(std::string *why)
{
	const auto refuse = [&](const char *reason, const HardDrive *drive = nullptr) {
		char text[128];
		snprintf(text, sizeof text, "%s, 0x%08X, %02X %02X", reason, static_cast<unsigned>(drive ? drive->status : 0), drive ? drive->ata.features : 0, drive ? drive->ata.command : 0);
		if (why)
			*why = text;
		return std::nullopt;
	};
	const auto *const handler = reinterpret_cast<const uint32_t *>(HANDLER);
	if (XboxKrnlVersion->build != KERNEL_BUILD || !MmIsAddressValid(reinterpret_cast<void *>(HANDLER))
		|| !std::equal(std::begin(HANDLER_START), std::end(HANDLER_START), handler))
		return refuse("not the kernel it was written for");
	HardDrive drive;
	if (!drive.ready())
		return refuse("no hard drive");
	const auto model = x360::parse_identity(drive.read(ATA_IDENTIFY, 0));
	if (!model)
		return refuse("no identity, or no SMART", &drive);
	const std::string data = drive.read(ATA_SMART, SMART_READ_DATA);
	if (data.empty())
		return refuse("no SMART data", &drive);
	const std::string thresholds = drive.read(ATA_SMART, SMART_READ_THRESHOLDS);
	const bool fails = drive.send(ATA_SMART, SMART_RETURN_STATUS, 0) && drive.ata.cylinder_low == SMART_FAILS_LOW && drive.ata.cylinder_high == SMART_FAILS_HIGH;
	auto health = x360::parse_health(data, thresholds, fails);
	if (!health)
		return refuse("the SMART data's sum is wrong");
	health->model = *model;
	return health;
}
