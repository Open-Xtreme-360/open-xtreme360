// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/library.h"

namespace x360 {

struct FileEntry {
	std::string name;
	bool folder = false;
	uint64_t bytes = 0; // a folder's isn't known
};

// What a folder holds, the folders first and each by name. Paths are such as "hdd:/Games", a drive's ending in "/".
std::vector<FileEntry> list_entries(const std::string &folder);
// A faster way to what it holds, in any order, for where asking for each file's size takes long. Nothing if it isn't for that folder.
using ListFolder = std::optional<std::vector<FileEntry>> (*)(const std::string &folder);
void set_folder_lister(ListFolder lister);
// The folder's and the name's path, whether or not the folder is a drive.
std::string join_path(const std::string &folder, std::string_view name);
// A folder with all it has, or a file. False if something of it stays.
bool delete_tree(const std::string &path);
// Makes the folder and those it's in.
bool make_path(const std::string &path);
// What only the console or the launcher itself may change: a drive, profiles, DashLaunch and the launcher's folder.
bool is_protected(const std::string &path);
// Whether every one of the console's file systems takes it as a name.
bool is_file_name(std::string_view name);

enum class FileAction { Copy, Move, Delete, Rename, MakeFolder };

struct FileItem {
	std::string from; // a file or a folder with all it has; unused to make a folder
	std::string to;   // the whole path it's to have; unused to delete
};

// The items that take a game to a hard drive, in the order that leaves no half game in sight. Folders go to Games,
// or to Apps if app, and packages to Content.
std::vector<FileItem> game_items(const Game &game, const std::string &hard_drive, bool app);
// Those that take it to another drive, to the same folders it has on its own.
std::vector<FileItem> items_to_drive(const Game &game, const std::string &root);
// The items that delete a game.
std::vector<FileItem> game_files(const Game &game);

struct FileJob {
	FileAction action = FileAction::Copy;
	std::vector<FileItem> items;
	bool verify = false; // read each copy back, for a memory that may be failing
};

enum class FileError { None, NoSpace, Exists, Protected, Read, Write, Damaged, Cancelled };

struct FileProgress {
	uint64_t done = 0, total = 0; // bytes, or items when there's nothing to copy
	std::string name;             // of the item it's on
	FileError error = FileError::None;
	bool finished = false;
};

// Does one job on a thread of its own. Nothing is ever replaced, and what's being copied has a hidden name until it's
// whole, so that a copy cut short leaves nothing that looks good.
class FileRunner {
public:
	explicit FileRunner(FileJob job, void (*on_start)() = nullptr);
	// Cancels what's left and cleans up.
	~FileRunner();
	FileRunner(const FileRunner &) = delete;
	FileRunner &operator=(const FileRunner &) = delete;

	void cancel() { stop_.store(true, std::memory_order_relaxed); }
	FileProgress progress() const;

private:
	FileError run(const FileJob &job);
	FileError copy_all(const FileItem &item, bool verify);
	FileError copy_tree(const std::string &from, const std::string &to, bool verify);
	FileError copy_file(const std::string &from, const std::string &to, uint64_t bytes);
	FileError compare(const std::string &from, const std::string &to);
	bool stopped() const { return stop_.load(std::memory_order_relaxed); }

	mutable std::mutex mutex_;
	std::string name_;
	FileError error_ = FileError::None;
	std::atomic<uint64_t> done_ = 0, total_ = 0;
	std::atomic<bool> finished_ = false;
	std::atomic<bool> stop_ = false;
	std::thread thread_; // last, as it uses all of the above
};

} // namespace x360
