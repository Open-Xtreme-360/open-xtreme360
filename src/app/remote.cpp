// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/remote.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <netinet/in.h>
#include <sys/stat.h>
#include <thread>

#include "app/launcher.h"
#include "core/file.h"
#include "core/files.h"
#include "platform/xbox/console.h"
#include "services/assistants.h"
#include "xsdk/gpu.h"
#include "xsdk/net.h"
#include "xsdk/present.h"
#ifdef XTREME360_DEV
#include "platform/xbox/hard_drive.h"
#include "platform/xbox/https.h"
#include "platform/xbox/memory_map.h"
#endif
#include "xsdk/thread.h"

namespace x360 {
namespace {

constexpr char SHOT_FILE[] = "game:/shot.tga";
// The screen has processor 0; the others keep off its core.
constexpr uint32_t FTP_THREAD = 2;

} // namespace

Remote remote;

namespace {

// On FTP's threads: has the screen's do it, and waits for what came of it.
std::string ask(std::string_view command)
{
	constexpr int WAIT_MS = 2000, STEP_MS = 10;
	static std::mutex one_at_a_time;
	const std::lock_guard lock(one_at_a_time);
	(void)remote.answered.take();
	remote.asked.put(std::string(command));
	for (int waited = 0; waited < WAIT_MS; waited += STEP_MS) {
		if (auto answer = remote.answered.take())
			return *answer;
		std::this_thread::sleep_for(std::chrono::milliseconds(STEP_MS));
	}
	(void)remote.asked.take();
	return refusal("The launcher is busy. Take a screenshot to see with what.");
}

} // namespace

void Launcher::start_ftp()
{
	if (account_.password.empty() || !interface_.settings().ftp)
		return;
	FtpSettings settings;
	settings.account = account_;
	settings.drives = { { "Hdd1", "hdd:/" }, { "Usb0", "usb0:/" }, { "Usb1", "usb1:/" }, { "Usb2", "usb2:/" } };
	if (internal_memory_)
		settings.drives.push_back({ "OnBoardMU", "xtmu:/" });
	settings.on_thread = [] { (void)xsdk_thread_move(FTP_THREAD); };
	settings.address = [] {
		in_addr address = {};
		return xsdk_net_address(&address) == 0 ? address.s_addr : 0;
	};
	settings.on_transfer = [](const FtpTransfer &transfer) {
		if (transfer.upload)
			remote.last_upload = time(nullptr);
	};
	settings.site = [](std::string_view command) -> std::optional<std::string> {
		if (command == "RESTART") {
			remote.restart = true;
		} else if (command == "STATUS" && remote.assistants) {
			const std::lock_guard lock(remote.status_mutex);
			return remote.status;
		} else if (command == "PHOTO" && remote.assistants) {
			remote.photo = true;
		} else if (command.starts_with("OPEN ") && remote.assistants) {
			remote.open.put(std::string(command.substr(5)));
		} else if (command.starts_with("COVERS ") && remote.assistants) {
			remote.covers.put(std::string(command.substr(7)));
		} else if (command.starts_with("ASK ") && remote.assistants) {
			return ask(command.substr(4));
		}
#ifdef XTREME360_DEV
		else if (command == "SHOT")
			remote.shot = true;
		else if (command.starts_with("LISTING ")) {
			// Whether a folder read at once says the same as its files asked one by one, and how long each takes.
			const std::string folder(command.substr(8));
			const auto began = std::chrono::steady_clock::now();
			const auto quick = list_hard_drive(folder);
			const auto half = std::chrono::steady_clock::now();
			size_t wrong = 0;
			for (const FileEntry &entry : quick.value_or(std::vector<FileEntry>())) {
				struct stat info;
				wrong += stat(join_path(folder, entry.name).c_str(), &info) != 0 || S_ISDIR(info.st_mode) != entry.folder || (!entry.folder && file_bytes(info.st_size) != entry.bytes);
			}
			const auto ms = [](auto from, auto to) { return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count()) + " ms"; };
			return std::to_string(quick ? quick->size() : 0) + " in " + ms(began, half) + ", one by one " + ms(half, std::chrono::steady_clock::now()) + ", " + std::to_string(wrong) + " differ";
		}
		else if (command == "STUCK")
			remote.stuck = true;
		else if (command == "HEALTH") {
			std::string why;
			const auto health = read_drive_health(&why);
			if (!health)
				return why;
			return health->model + ": state " + std::to_string(health->state) + ", moved " + std::to_string(health->moved_sectors) + ", unreadable "
				+ std::to_string(health->unreadable_sectors) + ", hours " + std::to_string(health->hours.value_or(0)) + ", degrees " + std::to_string(health->degrees.value_or(0));
		}
		else if (command.starts_with("GAMES ")) {
			// Another catalog, whose key is beside it ending in .pem, and the free game to bring from it to a folder of its own.
			const std::string rest(command.substr(6)), url = rest.substr(0, rest.find(' ')), id = rest.substr(std::min(rest.size(), url.size() + 1));
			PluginStore store({ "hdd:/Xtreme360/games-test", XTREME360_VERSION, url, web_get({ url + ".pem", 4096, nullptr, nullptr }).body,
				[](const Get &get) { return get.url.starts_with("https:") ? https_get(get) : web_get(get); }, nullptr, "hdd:/Xtreme360/games-test/Roms" });
			store.look();
			store.install(FREE_GAME + id);
			for (int waited = 0; waited < 400 && store.status().state != PluginStatus::Idle; waited++)
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			const std::vector<FreeGame> games = store.games();
			return std::to_string(games.size()) + " games, error " + std::to_string(store.status().error) + ", here "
				+ std::to_string(std::count_if(games.begin(), games.end(), [](const FreeGame &game) { return game.here; }));
		}
		else if (command.starts_with("SAVES ")) {
			// A server's address, a folder in the place of a drive's root and, to restore, a title ID and a version.
			std::vector<std::string> words;
			for (size_t at = 6; at < command.size();) {
				const size_t end = std::min(command.find(' ', at), command.size());
				words.emplace_back(command.substr(at, end - at));
				at = end + 1;
			}
			const auto who = signed_in();
			if (words.size() < 2 || !who)
				return refusal("An address, a folder, and someone signed in.");
			SaveBackup saves({ web_get, open_pull(), open_push(), nullptr });
			const SaveOwner owner = { words[0], { { words[1], console_mark() } }, who->id };
			if (words.size() == 4)
				saves.restore(owner, static_cast<uint32_t>(strtoul(words[2].c_str(), nullptr, 16)), words[3], console_mark());
			else
				saves.back_up(owner);
			for (int waited = 0; waited < 400 && saves.status().state <= SaveBackupStatus::Restoring; waited++)
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			const SaveBackupStatus status = saves.status();
			return "state " + std::to_string(status.state) + ", problem " + std::to_string(status.problem) + ", sent " + std::to_string(status.sent) + ", games " + std::to_string(status.games->size());
		}
		else if (command == "MEMORY")
			return list_memory();
		else if (command.starts_with("POKE ")) {
			char *end = nullptr;
			const unsigned long address = strtoul(command.data() + 5, &end, 16);
			*reinterpret_cast<volatile uint32_t *>(address) = strtoul(end, nullptr, 16);
		}
		else if (command.starts_with("PEEK ")) {
			// An address and a number of 32-bit words, both in hexadecimal: what's there, to look into a plug-in that's stuck.
			char *end = nullptr;
			const unsigned long address = strtoul(command.data() + 5, &end, 16), words = std::min(strtoul(end, nullptr, 16), 64ul);
			std::string text;
			for (unsigned long i = 0; i < words; i++) {
				char word[10];
				snprintf(word, sizeof word, "%08X ", static_cast<unsigned>(MmIsAddressValid(reinterpret_cast<void *>(address + i * 4))
					? reinterpret_cast<const volatile uint32_t *>(address)[i] : 0xBADBADFF));
				text += word;
			}
			return text;
		}
		else if (command.starts_with("PRESS ")) {
			// Buttons in hexadecimal, one press after the other, to go through the screens from a computer.
			std::vector<uint16_t> presses;
			const std::string list(command.substr(6));
			for (char *at = const_cast<char *>(list.c_str()), *end = nullptr;; at = end) {
				const unsigned long press = strtoul(at, &end, 16);
				if (end == at)
					break;
				presses.push_back(static_cast<uint16_t>(press));
			}
			remote.presses.put(std::move(presses));
		}
		else if (command.starts_with("PLAY "))
			remote.play.put(std::string(command.substr(5)));
		else if (command == "CHECK" || command == "CHECK HDD")
			remote.check = command == "CHECK" ? 1 : 2;
#endif
		else {
			return std::nullopt;
		}
		return "OK";
	};
	ftp_ = std::make_shared<FtpServer>(std::move(settings));
}

// The frame that was just queued, as a .tga, to check the drawing from a PC.
void Launcher::save_shot(uint32_t address) const
{
	XsdkTexture frame;
	if (!NT_SUCCESS(xsdk_gpu_wait(xsdk_gpu_fence(), BEGIN_TIMEOUT_MS))
		|| !NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, width_, height_, 1, true)))
		return;
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	constexpr uint32_t ROWS_AT_ONCE = 32;
	std::vector<uint8_t> rows(size_t{ width_ } * 4 * ROWS_AT_ONCE);
	const uint8_t header[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<uint8_t>(width_), static_cast<uint8_t>(width_ >> 8),
		static_cast<uint8_t>(height_), static_cast<uint8_t>(height_ >> 8), 32, 0x28 };
	FILE *const file = fopen(SHOT_FILE, "wb");
	if (!file)
		return;
	fwrite(header, 1, sizeof header, file);
	for (uint32_t y = 0; y < height_; y += ROWS_AT_ONCE) {
		const uint32_t count = std::min(ROWS_AT_ONCE, height_ - y);
		xsdk_texture_download_rows(&frame, 0, y, count, rows.data(), width_ * 4);
		fwrite(rows.data(), 1, size_t{ width_ } * 4 * count, file);
	}
	fclose(file);
}

// The same for an assistant, at half the size, which is quick to send. The GPU copies the frame that was just drawn, and
// the disk's thread does the rest, so the screen doesn't wait.
void Launcher::take_photo()
{
	const std::shared_ptr<XsdkTexture> frame(new XsdkTexture(), [](XsdkTexture *texture) {
		xsdk_texture_free(texture);
		delete texture;
	});
	if (!NT_SUCCESS(xsdk_texture_create(frame.get(), XSDK_FORMAT_A8R8G8B8, width_, height_, 1, true)))
		return;
	xsdk_gpu_set_resolve_clears(false, false);
	xsdk_gpu_resolve_texture(frame.get(), 0);
	xsdk_gpu_set_resolve_clears(true, false);
	worker_->post([frame, fence = xsdk_gpu_fence(), width = width_ / 2, height = height_ / 2] {
		for (uint32_t waited = 0; !xsdk_gpu_fence_done(fence); waited++) {
			if (waited == BEGIN_TIMEOUT_MS)
				return;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		const char header[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<char>(width), static_cast<char>(width >> 8),
			static_cast<char>(height), static_cast<char>(height >> 8), 24, 0x20 };
		std::string photo(header, sizeof header);
		photo.reserve(sizeof header + size_t{ width } * height * 3);
		const uint32_t pitch = width * 8;
		std::vector<uint8_t> rows(size_t{ pitch } * 2);
		for (uint32_t y = 0; y < height; y++) {
			xsdk_texture_download_rows(frame.get(), 0, y * 2, 2, rows.data(), pitch);
			for (uint32_t x = 0; x < width; x++) {
				for (uint32_t color = 3; color > 0; color--) { // after the alpha: red, green, blue
					const uint8_t *const at = rows.data() + size_t{ x } * 8 + color;
					photo += static_cast<char>((at[0] + at[4] + at[pitch] + at[pitch + 4] + 2) / 4);
				}
			}
		}
		(void)save_file(SHOT_FILE, photo);
	});
}

} // namespace x360
