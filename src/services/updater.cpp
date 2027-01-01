// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/updater.h"

#include <algorithm>
#include <charconv>
#include <ctime>
#include <memory>

#include <cJSON.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

#include "core/file.h"

namespace x360 {
namespace {

constexpr size_t LIST_BYTES_MAX = 1024 * 1024, DESCRIPTION_BYTES_MAX = 4096, PROGRAM_BYTES_MAX = 32 * 1024 * 1024;
constexpr char DESCRIPTION[] = "update.json", SIGNATURE[] = "update.json.sig";
constexpr int OK = 200;
// December 2026. A clock before this can't tell whether a site's certificate is good.
constexpr time_t EARLIEST = 1796083200;

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

Json parse(std::string_view text) { return { cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete }; }

std::string text_of(const cJSON *object, const char *name)
{
	const cJSON *const value = cJSON_GetObjectItemCaseSensitive(object, name);
	return cJSON_IsString(value) ? value->valuestring : "";
}

std::string url_of(const Release &release, std::string_view name)
{
	const auto file = std::find_if(release.files.begin(), release.files.end(), [&](const ReleaseFile &one) { return one.name == name; });
	return file == release.files.end() ? "" : file->url;
}

} // namespace

std::optional<Version> parse_version(std::string_view text)
{
	if (text.starts_with('v'))
		text.remove_prefix(1);
	Version version;
	const char *at = text.data(), *const end = at + text.size();
	for (size_t i = 0; i < version.size(); i++) {
		if (i && (at == end || *at++ != '.'))
			return std::nullopt;
		if (at == end || *at < '0' || *at > '9')
			return std::nullopt;
		const auto [next, error] = std::from_chars(at, end, version[i]);
		if (error != std::errc())
			return std::nullopt;
		at = next;
	}
	return version;
}

std::optional<Release> newest_release(std::string_view text)
{
	const Json json = parse(text);
	std::optional<Release> newest;
	const cJSON *one;
	cJSON_ArrayForEach(one, json.get()) {
		const auto version = parse_version(text_of(one, "tag_name"));
		if (!version || (newest && *version <= newest->version))
			continue;
		Release release = { *version, {} };
		const cJSON *file;
		cJSON_ArrayForEach(file, cJSON_GetObjectItemCaseSensitive(one, "assets"))
			release.files.push_back({ text_of(file, "name"), text_of(file, "browser_download_url") });
		if (!url_of(release, DESCRIPTION).empty() && !url_of(release, SIGNATURE).empty())
			newest = std::move(release);
	}
	return newest;
}

std::string notes_of(std::string_view text, const Version &version)
{
	constexpr size_t NOTES_BYTES_MAX = 16 * 1024;
	const Json json = parse(text);
	const cJSON *one;
	cJSON_ArrayForEach(one, json.get()) {
		if (parse_version(text_of(one, "tag_name")) == version)
			return text_of(one, "body").substr(0, NOTES_BYTES_MAX);
	}
	return {};
}

std::optional<UpdateFile> parse_update(std::string_view text)
{
	const Json json = parse(text);
	const UpdateFile file = { text_of(json.get(), "version"), text_of(json.get(), "file"), text_of(json.get(), "sha256"),
		static_cast<uint64_t>(std::max(0.0, cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(json.get(), "size")))) };
	// The app's name, so that nothing else signed with the same key passes for it.
	if (text_of(json.get(), "app") != "xtreme360" || !parse_version(file.version) || file.name.empty() || file.sha256.size() != 64
		|| !file.size || file.size > PROGRAM_BYTES_MAX)
		return std::nullopt;
	return file;
}

bool is_signed(std::string_view data, std::string_view signature, const std::string &public_key)
{
	const auto bytes = [](std::string_view text) { return reinterpret_cast<const unsigned char *>(text.data()); };
	unsigned char hash[32];
	mbedtls_pk_context key;
	mbedtls_pk_init(&key);
	// The key's size counts the zero at its end.
	const bool good = mbedtls_sha256(bytes(data), data.size(), hash, 0) == 0
		&& mbedtls_pk_parse_public_key(&key, bytes(public_key), public_key.size() + 1) == 0 && mbedtls_pk_can_do(&key, MBEDTLS_PK_ECDSA)
		&& mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, hash, sizeof hash, bytes(signature), signature.size()) == 0;
	mbedtls_pk_free(&key);
	return good;
}

std::string sha256(std::string_view data)
{
	unsigned char hash[32];
	if (mbedtls_sha256(reinterpret_cast<const unsigned char *>(data.data()), data.size(), hash, 0) != 0)
		return "";
	std::string text;
	for (const unsigned char byte : hash) {
		text += "0123456789abcdef"[byte >> 4];
		text += "0123456789abcdef"[byte & 15];
	}
	return text;
}

UpdateStatus::Error network_error() { return time(nullptr) < EARLIEST ? UpdateStatus::Clock : UpdateStatus::Network; }

Updater::Updater(UpdateSettings settings) : settings_(std::move(settings)) {}

Updater::~Updater()
{
	stop_ = true;
	if (thread_.joinable())
		thread_.join();
}

UpdateStatus Updater::status() const
{
	const std::lock_guard lock(mutex_);
	UpdateStatus status = status_;
	if (status.state == UpdateStatus::Downloading && file_.size)
		status.percent = static_cast<int>(std::min<uint64_t>(100, received_ * 100 / file_.size));
	return status;
}

std::shared_ptr<const std::string> Updater::notes() const
{
	const std::lock_guard lock(mutex_);
	return notes_;
}

void Updater::set(UpdateStatus status)
{
	const std::lock_guard lock(mutex_);
	status_ = std::move(status);
}

void Updater::start(void (Updater::*work)())
{
	if (thread_.joinable())
		thread_.join();
	thread_ = std::thread([this, work] {
		if (settings_.on_thread)
			settings_.on_thread();
		(this->*work)();
	});
}

void Updater::check()
{
	const UpdateStatus::State state = status().state;
	if (state == UpdateStatus::Checking || state == UpdateStatus::Downloading || state == UpdateStatus::Installed)
		return;
	set({ UpdateStatus::Checking });
	start(&Updater::look);
}

void Updater::install()
{
	UpdateStatus now = status();
	if (now.state != UpdateStatus::Available)
		return;
	received_ = 0;
	now.state = UpdateStatus::Downloading;
	set(std::move(now));
	start(&Updater::bring);
}

HttpAnswer Updater::get(const std::string &url, size_t bytes_max, std::atomic<uint64_t> *received) const
{
	return settings_.fetch({ url, bytes_max, &stop_, received });
}

void Updater::look()
{
	const auto fail = [this](UpdateStatus::Error error) { set({ UpdateStatus::Failed, error, "", 0 }); };
	const HttpAnswer list = get(settings_.releases_url, LIST_BYTES_MAX);
	if (list.status != OK)
		return fail(network_error());
	const auto release = newest_release(list.body);
	const auto running = parse_version(settings_.running);
	if (std::string notes = running ? notes_of(list.body, *running) : ""; !notes.empty()) {
		auto kept = std::make_shared<const std::string>(std::move(notes));
		const std::lock_guard lock(mutex_);
		notes_ = std::move(kept);
	}
	if (!release || !running || release->version <= *running)
		return set({ UpdateStatus::Current });
	const HttpAnswer description = get(url_of(*release, DESCRIPTION), DESCRIPTION_BYTES_MAX), signature = get(url_of(*release, SIGNATURE), DESCRIPTION_BYTES_MAX);
	if (description.status != OK || signature.status != OK)
		return fail(UpdateStatus::Network);
	// What's signed says the version, as the release's name could be anything.
	const auto file = is_signed(description.body, signature.body, settings_.public_key) ? parse_update(description.body) : std::nullopt;
	if (!file || parse_version(file->version) != release->version || url_of(*release, file->name).empty())
		return fail(UpdateStatus::Untrusted);
	const std::lock_guard lock(mutex_);
	file_ = *file;
	file_url_ = url_of(*release, file->name);
	status_ = { UpdateStatus::Available, UpdateStatus::None, file->version, 0 };
}

void Updater::bring()
{
	const auto fail = [this](UpdateStatus::Error error) { set({ UpdateStatus::Failed, error, "", 0 }); };
	const HttpAnswer program = get(file_url_, file_.size, &received_);
	if (program.status != OK || (stop_ && program.body.size() != file_.size))
		return fail(UpdateStatus::Network);
	if (program.body.size() != file_.size || sha256(program.body) != file_.sha256)
		return fail(UpdateStatus::Untrusted);
	if (!settings_.previous.empty()) {
		const std::string now = load_file(settings_.program, PROGRAM_BYTES_MAX);
		if (now.empty() || !save_file(settings_.previous, now))
			return fail(UpdateStatus::Storage);
	}
	if (!save_file(settings_.program, program.body))
		return fail(UpdateStatus::Storage);
	set({ UpdateStatus::Installed, UpdateStatus::None, file_.version, 100 });
}

} // namespace x360
