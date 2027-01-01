// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "services/http.h"

namespace x360 {

using Version = std::array<int, 3>;
// From "0.0.1", "v0.0.1-beta" or "0.0.1 beta": what follows the numbers doesn't count, so every release raises them.
std::optional<Version> parse_version(std::string_view text);

// A release's file on the network.
struct ReleaseFile {
	std::string name, url;
};
struct Release {
	Version version = {};
	std::vector<ReleaseFile> files;
};
// The highest of GitHub's list of releases that can be installed from here, which has a signed description.
std::optional<Release> newest_release(std::string_view json);
// What the list says of a version, in Markdown, or nothing.
std::string notes_of(std::string_view json, const Version &version);

// What update.json says of the new program, once its signature was checked.
struct UpdateFile {
	std::string version, name, sha256; // in lower case hexadecimal
	uint64_t size = 0;
};
std::optional<UpdateFile> parse_update(std::string_view json);

// ECDSA over SHA-256, with the public key as PEM.
bool is_signed(std::string_view data, std::string_view signature, const std::string &public_key);
std::string sha256(std::string_view data);

struct UpdateStatus {
	enum State { Idle, Checking, Current, Available, Downloading, Installed, Failed };
	enum Error { None, Network, Clock, Untrusted, Storage };
	State state = Idle;
	Error error = None;
	std::string version = {}; // the one that's available
	int percent = 0;
	bool operator==(const UpdateStatus &) const = default;
};

// Why the network didn't answer: a console whose clock is wrong can't check a site's certificate.
UpdateStatus::Error network_error();

struct UpdateSettings {
	std::string running; // this version
	std::string releases_url;
	std::string public_key;
	std::string program;  // the .xex to replace
	std::string previous; // where the replaced one is kept; empty to not keep it
	Fetch fetch;
	void (*on_thread)() = nullptr;
};

// Looks for a new version and installs it, on a thread of its own. Nothing is written before the signature, the size and the
// hash are right, and a version that isn't newer is never taken.
class Updater {
public:
	explicit Updater(UpdateSettings settings);
	~Updater(); // gives up what's running
	Updater(const Updater &) = delete;
	Updater &operator=(const Updater &) = delete;

	// Each does nothing while the other runs.
	void check();
	void install(); // what check found
	UpdateStatus status() const;
	// What GitHub says of this version, once check brought it; null until then, or if it says nothing.
	std::shared_ptr<const std::string> notes() const;

private:
	void start(void (Updater::*work)());
	void look();
	void bring();
	void set(UpdateStatus status);
	HttpAnswer get(const std::string &url, size_t bytes_max, std::atomic<uint64_t> *received = nullptr) const;

	const UpdateSettings settings_;
	mutable std::mutex mutex_;
	UpdateStatus status_;
	std::shared_ptr<const std::string> notes_;
	UpdateFile file_;
	std::string file_url_;
	std::atomic<uint64_t> received_ = 0;
	std::atomic<bool> stop_ = false;
	std::thread thread_;
};

} // namespace x360
