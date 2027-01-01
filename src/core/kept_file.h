// SPDX-License-Identifier: GPL-3.0-or-later
// What's the user's: settings, look, games' time and favorites. It has to outlive updates, a step back to an older version
// and a failing disk. Each file has a copy beside it, saved right after it, and up to three snapshots in a folder.
//
// Versions only ever add to these files. What one doesn't know it leaves as it is, so nothing may change its name or meaning.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/file.h"

namespace x360 {

// In every .json kept. Those before it dropped what they didn't know, so what's missing is taken from the copy.
inline constexpr int KEPT_VERSION = 2;
inline constexpr char BACKUP_FOLDER[] = "backup"; // beside the files

struct KeptFile {
	std::string text; // empty if it's nowhere
	bool recovered = false; // from the copy or a snapshot, as the file is gone or damaged
};
KeptFile load_kept(const std::string &path, size_t bytes_max);

// What this version makes of a file's text: reads it and writes it again.
using Rewrite = std::string (*)(const std::string &text);
// Saves a .json with what this version doesn't know left as it was, and its copy. Without rewrite, the text as it is.
SaveResult save_kept(const std::string &path, std::string_view text, size_t bytes_max, Rewrite rewrite = nullptr);

// Keeps how the files are now, if they changed since the last snapshot and that one is a day old or another version's.
// Each goes by its own name, unless a name is given. The oldest of four goes. Whether it made one.
struct SnapshotFile {
	std::string path, name;
};
bool take_snapshot(const std::string &backup_folder, const std::vector<SnapshotFile> &files, const std::string &version, int64_t now);
// The newest good one of a name, or empty.
std::string from_snapshots(const std::string &backup_folder, const std::string &name, size_t bytes_max);
// The names in the newest snapshot.
std::vector<std::string> snapshot_names(const std::string &backup_folder);

} // namespace x360
