// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"

#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstdio>
#include <dirent.h>
#include <memory>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <utility>

#include "core/file.h"
#include "core/text.h"

namespace x360 {
namespace {

ListFolder folder_lister = nullptr;

// Large, as each read has the drive's head move, and more than one, so that one drive reads while the other writes.
constexpr size_t BLOCK_BYTES = 1024 * 1024;
constexpr size_t BLOCKS = 3;
// A file takes whole clusters, and a drive filled to the last one is slow.
constexpr uint64_t CLUSTER_BYTES = 16 * 1024;
constexpr uint64_t SPARE_BYTES = 32 * 1024 * 1024;
constexpr size_t NAME_BYTES_MAX = 42; // FATX's
constexpr char PART[] = ".xtpart";

struct CloseFile {
	void operator()(FILE *file) const { fclose(file); }
};
using File = std::unique_ptr<FILE, CloseFile>;

File open_file(const std::string &path, const char *mode)
{
	File file(fopen(path.c_str(), mode));
	if (file)
		setvbuf(file.get(), nullptr, _IONBF, 0);
	return file;
}

bool exists(const std::string &path)
{
	struct stat info;
	return stat(path.c_str(), &info) == 0;
}

bool is_folder(const std::string &path)
{
	struct stat info;
	return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

std::string drive_of(const std::string &path)
{
	const size_t colon = path.find(':');
	return colon == std::string::npos ? std::string() : path.substr(0, colon);
}

std::string parent_of(const std::string &path) { return path.substr(0, path.rfind('/')); }
std::string name_of(const std::string &path) { return path.substr(path.rfind('/') + 1); }

bool remove_tree(const std::string &path)
{
	if (is_folder(path)) {
		for (const FileEntry &entry : list_entries(path)) {
			if (!remove_tree(join_path(path, entry.name)))
				return false;
		}
		return rmdir(path.c_str()) == 0;
	}
	return remove(path.c_str()) == 0;
}

bool make_folders(const std::string &path)
{
	const std::string parent = parent_of(path);
	if (path.empty() || path.ends_with(':') || is_folder(path))
		return true;
	return parent != path && make_folders(parent) && (mkdir(path.c_str(), 0777) == 0 || is_folder(path));
}

// What it holds and, for the space it takes, in whole clusters.
void measure(const std::string &path, uint64_t &bytes, uint64_t &space)
{
	struct stat info;
	if (stat(path.c_str(), &info) != 0)
		return;
	space += CLUSTER_BYTES;
	if (S_ISDIR(info.st_mode)) {
		for (const FileEntry &entry : list_entries(path)) {
			if (entry.folder) {
				measure(join_path(path, entry.name), bytes, space);
				continue;
			}
			bytes += entry.bytes;
			space += CLUSTER_BYTES + entry.bytes;
		}
		return;
	}
	bytes += file_bytes(info.st_size);
	space += file_bytes(info.st_size);
}

} // namespace

void set_folder_lister(ListFolder lister) { folder_lister = lister; }

bool delete_tree(const std::string &path) { return remove_tree(path); }
bool make_path(const std::string &path) { return make_folders(path); }

std::vector<FileEntry> list_entries(const std::string &folder)
{
	std::optional<std::vector<FileEntry>> quick = folder_lister ? folder_lister(folder) : std::nullopt;
	std::vector<FileEntry> entries = quick ? std::move(*quick) : std::vector<FileEntry>();
	DIR *const directory = quick ? nullptr : opendir(folder.c_str());
	while (const dirent *const found = directory ? readdir(directory) : nullptr) {
		FileEntry entry = { .name = found->d_name };
		struct stat info;
		if (entry.name == "." || entry.name == ".." || stat(join_path(folder, entry.name).c_str(), &info) != 0)
			continue;
		entry.folder = S_ISDIR(info.st_mode);
		entry.bytes = entry.folder ? 0 : file_bytes(info.st_size);
		entries.push_back(std::move(entry));
	}
	if (directory)
		closedir(directory);
	std::sort(entries.begin(), entries.end(), [](const FileEntry &a, const FileEntry &b) {
		if (a.folder != b.folder)
			return a.folder;
		const int order = fold_text(a.name).compare(fold_text(b.name));
		return order ? order < 0 : a.name < b.name;
	});
	return entries;
}

std::string join_path(const std::string &folder, std::string_view name)
{
	return folder + (folder.ends_with('/') ? "" : "/") + std::string(name);
}

bool is_protected(const std::string &path)
{
	const std::string key = fold_text(path);
	const size_t start = key.find(":/");
	if (start == std::string::npos || start + 2 >= key.size() || key.contains("/../") || key.ends_with("/.."))
		return true;
	const std::string_view inside = std::string_view(key).substr(start + 2);
	const std::string_view top = inside.substr(0, inside.find('/'));
	if (key.starts_with("usb"))
		return false;
	if (!key.starts_with("hdd:") && !key.starts_with("xtmu:"))
		return true;
	if (top == "xtreme360" || top == "app" || top == "cache" || top == "launch.ini" || top == "name.txt" || top == "badupdatepayload")
		return true;
	// Games are under Content's folder of zeros; all else there is profiles and the console's own.
	constexpr std::string_view GAMES = "content/0000000000000000/";
	return top == "content" && !(inside.starts_with(GAMES) && inside.size() > GAMES.size());
}

bool is_file_name(std::string_view name)
{
	return !name.empty() && name.size() <= NAME_BYTES_MAX && name != "." && name != ".." && !name.starts_with(' ')
		&& !name.ends_with(' ') && !name.ends_with('.')
		&& std::all_of(name.begin(), name.end(), [](char c) {
			   return c >= ' ' && c < 0x7F && !std::string_view("<>:\"/\\|?*+,;=").contains(c);
		   });
}

std::vector<FileItem> game_files(const Game &game)
{
	if (is_folder_game(game.kind))
		return { { parent_of(game.path), "" } };
	std::vector<FileItem> items = { { game.path, "" } };
	if (game.kind == GameKind::Rom) {
		for (const std::string &path : rom_files(game.path)) {
			struct stat info;
			if (path != game.path && stat(path.c_str(), &info) == 0)
				items.push_back({ path, "" });
		}
		return items;
	}
	if (is_folder(game.path + ".data"))
		items.push_back({ game.path + ".data", "" });
	return items;
}

std::vector<FileItem> game_items(const Game &game, const std::string &hard_drive, bool app)
{
	std::vector<FileItem> items = game_files(game);
	if (is_folder_game(game.kind)) {
		items[0].to = join_path(join_path(hard_drive, app ? "Apps" : "Games"), name_of(items[0].from));
		return items;
	}
	if (game.kind == GameKind::Rom) {
		// A game of many files keeps them in a folder of its own. The one that opens it goes last.
		std::string folder = join_path(join_path(hard_drive, "Roms"), game.system);
		if (items.size() > 1)
			folder = join_path(folder, name_of(game.path).substr(0, name_of(game.path).rfind('.')));
		for (FileItem &item : items)
			item.to = join_path(folder, name_of(item.from));
		std::reverse(items.begin(), items.end());
		return items;
	}
	char title[9];
	snprintf(title, sizeof title, "%08X", static_cast<unsigned>(game.title_id));
	const std::string folder = join_path(hard_drive, "Content/0000000000000000/") + title
		+ (game.kind == GameKind::Arcade ? "/000D0000/" : "/00007000/");
	for (FileItem &item : items)
		item.to = folder + name_of(item.from);
	// The package itself last: without it nothing shows.
	std::reverse(items.begin(), items.end());
	return items;
}

std::vector<FileItem> items_to_drive(const Game &game, const std::string &root)
{
	std::vector<FileItem> items = game_files(game);
	for (FileItem &item : items)
		item.to = root + item.from.substr(item.from.find(":/") + 2);
	// The one that opens it last: without it nothing shows.
	std::reverse(items.begin(), items.end());
	return items;
}

FileRunner::FileRunner(FileJob job, void (*on_start)())
	: thread_([this, job = std::move(job), on_start] {
		if (on_start)
			on_start();
		const FileError error = run(job);
		{
			const std::lock_guard lock(mutex_);
			error_ = error;
		}
		finished_.store(true, std::memory_order_release);
	})
{
}

FileRunner::~FileRunner()
{
	cancel();
	thread_.join();
}

FileProgress FileRunner::progress() const
{
	FileProgress progress;
	progress.finished = finished_.load(std::memory_order_acquire);
	progress.done = done_.load(std::memory_order_relaxed);
	progress.total = total_.load(std::memory_order_relaxed);
	const std::lock_guard lock(mutex_);
	progress.name = name_;
	progress.error = error_;
	return progress;
}

FileError FileRunner::run(const FileJob &job)
{
	const bool has_source = job.action != FileAction::MakeFolder, has_target = job.action != FileAction::Delete;
	const bool changes_source = has_source && job.action != FileAction::Copy;
	uint64_t bytes = 0, space = 0;
	bool copies = job.action == FileAction::Copy;
	for (const FileItem &item : job.items) {
		if ((changes_source && is_protected(item.from)) || (has_target && is_protected(item.to)))
			return FileError::Protected;
		// A folder can't go inside itself.
		if (has_source && has_target && (item.to + "/").starts_with(item.from + "/"))
			return FileError::Exists;
		if (has_source && !exists(item.from))
			return FileError::Read;
		if (has_target && exists(item.to))
			return FileError::Exists;
		if (job.action == FileAction::Move && drive_of(item.from) != drive_of(item.to))
			copies = true;
		if (copies)
			measure(item.from, bytes, space);
	}
	total_.store(copies ? bytes : job.items.size(), std::memory_order_relaxed);
	if (copies) {
		struct statvfs info;
		std::string folder = parent_of(job.items[0].to);
		while (!is_folder(folder) && folder.contains('/'))
			folder = parent_of(folder);
		if (statvfs((folder + "/").c_str(), &info) != 0)
			return FileError::Write;
		if (uint64_t{ info.f_bavail } * info.f_frsize < space + SPARE_BYTES)
			return FileError::NoSpace;
	}
	// Between drives nothing leaves its place until all of it is in the other, so that a game is never left in two halves.
	const bool across = copies && job.action == FileAction::Move;
	std::vector<std::string> placed;
	const auto fail = [&](FileError error) {
		for (const std::string &path : placed)
			(void)remove_tree(path);
		return error;
	};
	for (const FileItem &item : job.items) {
		if (stopped())
			return fail(FileError::Cancelled);
		{
			const std::lock_guard lock(mutex_);
			name_ = name_of(has_source ? item.from : item.to);
		}
		if (has_target && !make_folders(parent_of(item.to)))
			return fail(FileError::Write);
		FileError error = FileError::None;
		switch (job.action) {
		case FileAction::Copy: error = copy_all(item, job.verify); break;
		case FileAction::Move:
			if (copies) {
				error = copy_all(item, job.verify);
				if (error == FileError::None)
					placed.push_back(item.to);
				break;
			}
			[[fallthrough]];
		case FileAction::Rename: error = rename(item.from.c_str(), item.to.c_str()) == 0 ? FileError::None : FileError::Write; break;
		case FileAction::Delete: error = remove_tree(item.from) ? FileError::None : FileError::Write; break;
		case FileAction::MakeFolder: error = mkdir(item.to.c_str(), 0777) == 0 ? FileError::None : FileError::Write; break;
		}
		if (error != FileError::None)
			return fail(error);
		if (!copies)
			done_.fetch_add(1, std::memory_order_relaxed);
	}
	bool gone = true;
	// The one that opens it goes first, as it was the last to come.
	for (auto item = job.items.rbegin(); across && item != job.items.rend(); ++item)
		gone = remove_tree(item->from) && gone;
	if (!gone)
		return FileError::Write;
	return FileError::None;
}

FileError FileRunner::copy_all(const FileItem &item, bool verify)
{
	const std::string part = parent_of(item.to) + "/" + PART;
	// What a copy the power cut short left behind.
	if (exists(part) && !remove_tree(part))
		return FileError::Write;
	FileError error = copy_tree(item.from, part, verify);
	if (error == FileError::None && rename(part.c_str(), item.to.c_str()) != 0)
		error = FileError::Write;
	if (error != FileError::None && exists(part))
		(void)remove_tree(part);
	return error;
}

FileError FileRunner::copy_tree(const std::string &from, const std::string &to, bool verify)
{
	if (stopped())
		return FileError::Cancelled;
	struct stat info;
	if (stat(from.c_str(), &info) != 0)
		return FileError::Read;
	if (!S_ISDIR(info.st_mode)) {
		const FileError error = copy_file(from, to, file_bytes(info.st_size));
		return error == FileError::None && verify ? compare(from, to) : error;
	}
	if (mkdir(to.c_str(), 0777) != 0)
		return FileError::Write;
	for (const FileEntry &entry : list_entries(from)) {
		const FileError error = copy_tree(join_path(from, entry.name), join_path(to, entry.name), verify);
		if (error != FileError::None)
			return error;
	}
	return FileError::None;
}

FileError FileRunner::copy_file(const std::string &from, const std::string &to, uint64_t bytes)
{
	const File source = open_file(from, "rb");
	if (!source)
		return FileError::Read;
	File target = open_file(to, "wb");
	if (!target)
		return FileError::Write;

	struct Block {
		std::unique_ptr<char[]> data = std::make_unique_for_overwrite<char[]>(BLOCK_BYTES);
		size_t size = 0;
	};
	uint64_t copied = 0;
	bool bad_write = false;
	const auto write = [&](const Block &block) {
		bad_write = fwrite(block.data.get(), 1, block.size, target.get()) != block.size;
		copied += block.size;
		done_.fetch_add(block.size, std::memory_order_relaxed);
		return !bad_write;
	};
	if (bytes <= BLOCK_BYTES) {
		Block block;
		block.size = fread(block.data.get(), 1, BLOCK_BYTES, source.get());
		(void)write(block);
	} else {
		// One thread reads and this one writes, each on its own drive.
		std::array<Block, BLOCKS> blocks;
		std::mutex mutex;
		std::condition_variable changed;
		size_t filled = 0, emptied = 0;
		bool ended = false, quit = false;
		std::thread reader([&] {
			for (size_t i = 0;; i++) {
				{
					std::unique_lock lock(mutex);
					changed.wait(lock, [&] { return quit || i - emptied < BLOCKS; });
					if (quit)
						return;
				}
				Block &block = blocks[i % BLOCKS];
				block.size = fread(block.data.get(), 1, BLOCK_BYTES, source.get());
				const std::lock_guard lock(mutex);
				if (block.size)
					filled++;
				else
					ended = true;
				changed.notify_all();
				if (ended)
					return;
			}
		});
		for (size_t i = 0;; i++) {
			{
				std::unique_lock lock(mutex);
				changed.wait(lock, [&] { return ended || filled > i; });
				if (filled <= i)
					break;
			}
			const bool go_on = !stopped() && write(blocks[i % BLOCKS]);
			const std::lock_guard lock(mutex);
			emptied++;
			quit = !go_on;
			changed.notify_all();
			if (quit)
				break;
		}
		reader.join();
	}
	if (stopped())
		return FileError::Cancelled;
	if (bad_write || fflush(target.get()) != 0 || fsync(fileno(target.get())) != 0 || fclose(target.release()) != 0)
		return FileError::Write;
	return copied == bytes ? FileError::None : FileError::Read;
}

FileError FileRunner::compare(const std::string &from, const std::string &to)
{
	const File a = open_file(from, "rb"), b = open_file(to, "rb");
	std::vector<char> x(BLOCK_BYTES / 4), y(x.size());
	while (a && b) {
		const size_t count = fread(x.data(), 1, x.size(), a.get());
		if (fread(y.data(), 1, y.size(), b.get()) != count || !std::equal(x.begin(), x.begin() + static_cast<ptrdiff_t>(count), y.begin()))
			return FileError::Damaged;
		if (stopped())
			return FileError::Cancelled;
		if (!count)
			return FileError::None;
	}
	return FileError::Read;
}

} // namespace x360
