// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/plugin_store.h"

#include <algorithm>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

#include "core/file.h"
#include "core/files.h"

namespace x360 {
namespace {

constexpr size_t CATALOG_BYTES_MAX = 512 * 1024, SIGNATURE_BYTES_MAX = 4096, PLUGIN_BYTES_MAX = 64 * 1024;
constexpr int OK = 200;
constexpr char DESCRIPTION[] = "/plugin.json", CATALOG[] = "catalog.json", SIGNATURE[] = "catalog.json.sig";
// What's still on its way in, or out, has this after its name.
constexpr char PART[] = ".new";
// A plug-in keeps what's the user's in files that start with this, which its updates leave alone.
constexpr char USERS[] = "user-";

bool is_there(const std::string &path)
{
	struct stat info;
	return stat(path.c_str(), &info) == 0;
}

// Plug-ins have no folders inside theirs. What's the user's stays, and the folder with it. Whether nothing else did.
bool remove_folder(const std::string &folder)
{
	if (!is_there(folder))
		return true;
	bool users = false, whole = true;
	for (const FileEntry &entry : list_entries(folder)) {
		if (entry.name.starts_with(USERS))
			users = true;
		else
			whole &= ::remove(join_path(folder, entry.name).c_str()) == 0;
	}
	return users ? whole : rmdir(folder.c_str()) == 0;
}

bool move_users(const std::string &from, const std::string &to, bool replace)
{
	if (!is_there(from))
		return true;
	for (const FileEntry &entry : list_entries(from)) {
		if (entry.name.starts_with(USERS) && (replace || !is_there(join_path(to, entry.name)))
			&& rename(join_path(from, entry.name).c_str(), join_path(to, entry.name).c_str()) != 0)
			return false;
	}
	return true;
}

// Puts a whole new one where the old one was, with what the user has in it. Again from the start if it was cut short.
bool take_place(const std::string &part, const std::string &folder)
{
	// Without its description the old one no longer counts, so from here on the new one does.
	(void)remove((folder + DESCRIPTION).c_str());
	if (!move_users(folder, part, true))
		return false;
	return remove_folder(folder) && rename(part.c_str(), folder.c_str()) == 0;
}

} // namespace

PluginStore::PluginStore(PluginSettings settings) : settings_(std::move(settings)), thread_([this] { run(); }) {}

PluginStore::~PluginStore()
{
	{
		const std::lock_guard lock(mutex_);
		stop_ = true;
	}
	wake_.notify_one();
	thread_.join();
}

// With the lock. What's asked for shows at once, before the thread gets to it.
void PluginStore::show_next()
{
	status_.state = jobs_.empty() ? PluginStatus::Idle : jobs_.front().kind;
	status_.id = jobs_.empty() ? "" : jobs_.front().id;
	bytes_ = 0;
	if (!jobs_.empty())
		status_.error = UpdateStatus::None;
}

void PluginStore::post(Job job)
{
	{
		const std::lock_guard lock(mutex_);
		jobs_.push_back(std::move(job));
		if (status_.state == PluginStatus::Idle)
			show_next();
	}
	wake_.notify_one();
}

void PluginStore::look() { post({ PluginStatus::Looking, "" }); }
void PluginStore::install(const std::string &id) { post({ PluginStatus::Installing, id }); }
void PluginStore::check_games() { post({ PluginStatus::Looking, FREE_GAME }); }
void PluginStore::remove(const std::string &id) { post({ PluginStatus::Removing, id }); }

PluginStatus PluginStore::status() const
{
	const std::lock_guard lock(mutex_);
	PluginStatus status = status_;
	if (status.state == PluginStatus::Installing && bytes_)
		status.percent = static_cast<int>(std::min<uint64_t>(100, (before_ + received_) * 100 / bytes_));
	return status;
}

std::vector<Plugin> PluginStore::installed() const
{
	const std::lock_guard lock(mutex_);
	return installed_;
}

std::vector<Plugin> PluginStore::available() const
{
	const std::lock_guard lock(mutex_);
	return available_;
}

std::vector<FreeGame> PluginStore::games() const
{
	const std::lock_guard lock(mutex_);
	return games_;
}

void PluginStore::run()
{
	if (settings_.on_thread)
		settings_.on_thread();
	read_installed();
	read_kept_catalog();
	std::unique_lock lock(mutex_);
	for (;;) {
		show_next();
		wake_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
		if (stop_)
			return;
		const Job job = jobs_.front();
		lock.unlock();
		if (job.kind == PluginStatus::Looking && !job.id.empty()) {
			read_games();
			lock.lock();
			jobs_.erase(jobs_.begin());
			continue;
		}
		const bool game = job.id.starts_with(FREE_GAME);
		const UpdateStatus::Error error = game ? bring_game(job.id.substr(sizeof FREE_GAME - 1)) : job.kind == PluginStatus::Looking ? bring_catalog()
			: job.kind == PluginStatus::Installing ? bring(job.id)
												   : drop(job.id);
		if (game || job.kind == PluginStatus::Looking)
			read_games();
		else
			read_installed();
		lock.lock();
		jobs_.erase(jobs_.begin());
		status_.error = error;
		if (job.kind == PluginStatus::Looking && error == UpdateStatus::None && !std::exchange(status_.looked, true))
			changes_++; // the catalog's own may have been seen before this
	}
}

void PluginStore::read_games()
{
	// Only this thread changes them.
	std::vector<FreeGame> found = games();
	bool other = false;
	for (FreeGame &game : found) {
		const bool here = is_there(game_path(game));
		other |= std::exchange(game.here, here) != here;
	}
	if (!other)
		return;
	const std::lock_guard lock(mutex_);
	games_ = std::move(found);
	changes_++;
}

void PluginStore::read_installed()
{
	std::vector<Plugin> found;
	(void)mkdir(settings_.folder.c_str(), 0777);
	for (const FileEntry &entry : list_entries(settings_.folder)) {
		if (!entry.folder)
			continue;
		std::string name = entry.name;
		if (name.ends_with(PART)) {
			// One that came whole, its description being the last to be written, when the console was turned off.
			const std::string whole = name.substr(0, name.size() - (sizeof PART - 1));
			if (is_there(path(whole) + DESCRIPTION) || !is_there(path(name) + DESCRIPTION)) {
				(void)move_users(path(name), path(whole), false);
				(void)remove_folder(path(name));
				continue;
			}
			if (!take_place(path(name), path(whole)))
				continue;
			name = whole;
		}
		if (!is_there(path(name) + DESCRIPTION))
			continue;
		auto plugin = parse_plugin(load_file(path(name) + DESCRIPTION, PLUGIN_BYTES_MAX));
		if (plugin && plugin->id == name)
			found.push_back(std::move(*plugin));
	}
	std::sort(found.begin(), found.end(), [](const Plugin &a, const Plugin &b) { return a.id < b.id; });
	const std::lock_guard lock(mutex_);
	installed_ = std::move(found);
	changes_++;
}

bool PluginStore::take_catalog(const std::string &text, const std::string &signature)
{
	auto catalog = is_signed(text, signature, settings_.public_key) ? parse_catalog(text) : std::nullopt;
	const auto running = parse_version(settings_.running);
	if (!catalog || catalog->number < number_ || !running)
		return false;
	std::erase_if(catalog->plugins, [&](const Plugin &plugin) { return *parse_version(plugin.launcher) > *running; });
	for (FreeGame &game : catalog->games)
		game.here = !settings_.games_folder.empty() && is_there(game_path(game));
	const std::lock_guard lock(mutex_);
	number_ = catalog->number;
	available_ = std::move(catalog->plugins);
	games_ = std::move(catalog->games);
	changes_++;
	return true;
}

// The last one that came, to have something to show with no network.
void PluginStore::read_kept_catalog()
{
	if (is_there(path(CATALOG)) && is_there(path(SIGNATURE)))
		(void)take_catalog(load_file(path(CATALOG), CATALOG_BYTES_MAX), load_file(path(SIGNATURE), SIGNATURE_BYTES_MAX));
}

UpdateStatus::Error PluginStore::bring_catalog()
{
	const HttpAnswer catalog = settings_.fetch({ settings_.catalog_url, CATALOG_BYTES_MAX, &stop_, nullptr });
	const HttpAnswer signature = catalog.status == OK ? settings_.fetch({ settings_.catalog_url + ".sig", SIGNATURE_BYTES_MAX, &stop_, nullptr })
													  : HttpAnswer{};
	if (signature.status != OK)
		return network_error();
	const uint32_t had = number_;
	if (!take_catalog(catalog.body, signature.body))
		return UpdateStatus::Untrusted;
	if (number_ != had && (!save_file(path(CATALOG), catalog.body) || !save_file(path(SIGNATURE), signature.body)))
		return UpdateStatus::Storage;
	return UpdateStatus::None;
}

UpdateStatus::Error PluginStore::bring(const std::string &id)
{
	Plugin plugin;
	{
		const std::lock_guard lock(mutex_);
		const auto found = std::find_if(available_.begin(), available_.end(), [&](const Plugin &one) { return one.id == id; });
		if (found == available_.end())
			return UpdateStatus::Untrusted;
		plugin = *found;
		bytes_ = plugin.bytes();
		before_ = 0;
		received_ = 0;
	}
	const std::string folder = path(id), part = folder + PART;
	// One that couldn't take its place may already have what's the user's. It stays there, for the one that comes now.
	if (!remove_folder(part) || (!is_there(part) && mkdir(part.c_str(), 0777) != 0))
		return UpdateStatus::Storage;
	const auto fail = [&](UpdateStatus::Error error) {
		(void)remove_folder(part);
		return error;
	};
	for (const PluginFile &file : plugin.files) {
		const HttpAnswer answer = settings_.fetch({ plugin.url + file.name, static_cast<size_t>(file.bytes), &stop_, &received_ });
		if (answer.status != OK || stop_)
			return fail(network_error());
		if (answer.body.size() != file.bytes || sha256(answer.body) != file.sha256)
			return fail(UpdateStatus::Untrusted);
		if (!save_file(part + "/" + file.name, answer.body))
			return fail(UpdateStatus::Storage);
		const std::lock_guard lock(mutex_);
		before_ += file.bytes;
		received_ = 0;
	}
	if (!save_file(part + DESCRIPTION, plugin.json))
		return fail(UpdateStatus::Storage);
	return take_place(part, folder) ? UpdateStatus::None : UpdateStatus::Storage;
}

// From its author's address, and it's only kept if it's the one that was signed.
UpdateStatus::Error PluginStore::bring_game(const std::string &id)
{
	const std::vector<FreeGame> all = games();
	const auto game = std::find_if(all.begin(), all.end(), [&](const FreeGame &one) { return one.id == id; });
	if (game == all.end() || settings_.games_folder.empty())
		return UpdateStatus::Untrusted;
	const std::string to = game_path(*game);
	if (is_there(to))
		return UpdateStatus::None; // whatever has its name is the user's
	{
		const std::lock_guard lock(mutex_);
		bytes_ = game->file.bytes;
		before_ = 0;
		received_ = 0;
	}
	const HttpAnswer answer = settings_.fetch({ game->url, static_cast<size_t>(game->file.bytes), &stop_, &received_ });
	if (answer.status != OK || stop_)
		return network_error();
	if (answer.body.size() != game->file.bytes || sha256(answer.body) != game->file.sha256)
		return UpdateStatus::Untrusted;
	return make_path(settings_.games_folder + "/" + game->system) && save_file(to, answer.body) ? UpdateStatus::None : UpdateStatus::Storage;
}

UpdateStatus::Error PluginStore::drop(const std::string &id)
{
	// Only what's one of the installed, whatever was asked.
	const std::vector<Plugin> here = installed();
	if (std::none_of(here.begin(), here.end(), [&](const Plugin &plugin) { return plugin.id == id; }))
		return UpdateStatus::None;
	(void)::remove((path(id) + DESCRIPTION).c_str());
	return remove_folder(path(id)) ? UpdateStatus::None : UpdateStatus::Storage;
}

} // namespace x360
