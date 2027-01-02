// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/xbox/https.h"

#include <algorithm>
#include <memory>
#include <mutex>
#include <sys/socket.h>

#include <curl/curl.h>

#include "core/game_server.h"
#include "ui/assets.h"
#include "xsdk/log.h"

namespace {

constexpr int TRIES = 4;

struct Transfer {
	const x360::Get &get;
	std::string body;
};

size_t on_body(char *data, size_t size, size_t count, void *user)
{
	Transfer &transfer = *static_cast<Transfer *>(user);
	const size_t length = size * count;
	if (length > transfer.get.bytes_max - transfer.body.size())
		return 0;
	transfer.body.append(data, length);
	if (transfer.get.received)
		*transfer.get.received = transfer.body.size();
	return length;
}

struct Sending {
	const x360::Send &send;
	std::string body = {};
};

size_t on_give(char *to, size_t size, size_t count, void *user) { return static_cast<Sending *>(user)->send.give(to, size * count); }

size_t on_answer(char *data, size_t size, size_t count, void *user)
{
	constexpr size_t MOST = 4096;
	Sending &sending = *static_cast<Sending *>(user);
	if (sending.body.size() + size * count > MOST)
		return 0;
	sending.body.append(data, size * count);
	return size * count;
}

struct Pouring {
	CURL *curl;
	const x360::Stream &stream;
	uint64_t skip; // what a server that always begins at the beginning sends again
	bool begun = false;
};

size_t on_piece(char *data, size_t size, size_t count, void *user)
{
	Pouring &pouring = *static_cast<Pouring *>(user);
	const size_t length = size * count;
	if (!pouring.begun) {
		long status = 0;
		curl_easy_getinfo(pouring.curl, CURLINFO_RESPONSE_CODE, &status);
		if (status != 200 && status != 206)
			return 0;
		pouring.skip = status == 200 ? pouring.stream.from : 0;
		pouring.begun = true;
	}
	const size_t skipped = static_cast<size_t>(std::min<uint64_t>(pouring.skip, length));
	pouring.skip -= skipped;
	return skipped == length || pouring.stream.take({ data + skipped, length - skipped }) ? length : 0;
}

int on_progress(void *stop, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	return stop && *static_cast<const std::atomic<bool> *>(stop);
}

// Far hosts are several times faster with more room for what arrives (xsdk's guide, "Downloading").
int on_socket(void *, curl_socket_t socket, curlsocktype)
{
	const int size = 255 * 1024;
	(void)setsockopt(socket, SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
	return CURL_SOCKOPT_OK;
}

CURL *open_curl()
{
	static std::once_flag once;
	std::call_once(once, [] { (void)curl_global_init(CURL_GLOBAL_DEFAULT); });
	return curl_easy_init();
}

// What every transfer has in common. A server of the user's own may be on plain HTTP, at home.
void set_up(CURL *curl, const std::string &url, const char *protocols, const std::atomic<bool> *stop, char *error)
{
	const std::string_view authorities = x360::assets::certificates();
	curl_blob blob = { const_cast<char *>(authorities.data()), authorities.size(), CURL_BLOB_NOCOPY };
	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, protocols);
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, protocols);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
	curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &blob);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0"); // GitHub refuses to answer without one
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 15000L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 10L);
	curl_easy_setopt(curl, CURLOPT_SOCKOPTFUNCTION, on_socket);
	curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, on_progress);
	curl_easy_setopt(curl, CURLOPT_XFERINFODATA, stop);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
}

x360::HttpAnswer get_over(const x360::Get &get, const char *protocols)
{
	CURL *const curl = open_curl();
	if (!curl)
		return {};
	Transfer transfer = { get, {} };
	char error[CURL_ERROR_SIZE] = "";
	set_up(curl, get.url, protocols, get.stop, error);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_body);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
	CURLcode result = CURLE_OK;
	long status = 0;
	double seconds = 0;
	// A connection that drops goes on from where it was.
	for (int i = 0; i < TRIES; i++) {
		const size_t had = transfer.body.size();
		curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE, static_cast<curl_off_t>(had));
		result = curl_easy_perform(curl);
		double took = 0;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
		curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &took);
		seconds += took;
		const bool dropped = result == CURLE_PARTIAL_FILE || result == CURLE_RECV_ERROR || result == CURLE_OPERATION_TIMEDOUT || result == CURLE_GOT_NOTHING;
		if (result == CURLE_RANGE_ERROR)
			transfer.body.clear(); // it only begins at the beginning
		else if (!dropped || transfer.body.empty() || (get.stop && *get.stop))
			break;
	}
	curl_easy_cleanup(curl);
	const std::string site = x360::shown_url(get.url);
	xsdk_log_write("https: %s: %ld, %u bytes in %.1f s%s%s", site.substr(0, site.find('/')).c_str(), status, static_cast<unsigned>(transfer.body.size()),
		seconds, result == CURLE_OK ? "" : ": ", result == CURLE_OK ? "" : error[0] ? error : curl_easy_strerror(result));
	if (result != CURLE_OK)
		return {};
	return { status == 206 ? 200 : static_cast<int>(status), std::move(transfer.body) };
}

} // namespace

x360::HttpAnswer https_get(const x360::Get &get) { return get_over(get, "https"); }
x360::HttpAnswer web_get(const x360::Get &get) { return get_over(get, "http,https"); }

x360::Pull open_pull()
{
	// The same one for all, so that a game of many small files goes over one connection.
	const std::shared_ptr<CURL> shared(open_curl(), [](CURL *curl) {
		if (curl)
			curl_easy_cleanup(curl);
	});
	return [shared](const x360::Stream &stream) -> x360::StreamEnd {
		CURL *const curl = shared.get();
		if (!curl)
			return {};
		curl_easy_reset(curl);
		Pouring pouring = { curl, stream, 0 };
		char error[CURL_ERROR_SIZE] = "";
		set_up(curl, stream.url, "http,https", stream.stop, error);
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_piece);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, &pouring);
		// Not curl's own way, which gives up on a server that begins at the beginning.
		const std::string range = std::to_string(stream.from) + "-";
		if (stream.from)
			curl_easy_setopt(curl, CURLOPT_RANGE, range.c_str());
		const CURLcode result = curl_easy_perform(curl);
		long status = 0;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
		if (result != CURLE_OK && result != CURLE_WRITE_ERROR && result != CURLE_ABORTED_BY_CALLBACK)
			xsdk_log_write("download: from byte %llu: %s", static_cast<unsigned long long>(stream.from), error[0] ? error : curl_easy_strerror(result));
		return { static_cast<int>(status), result == CURLE_OK };
	};
}

x360::Push open_push()
{
	const std::shared_ptr<CURL> shared(open_curl(), [](CURL *curl) {
		if (curl)
			curl_easy_cleanup(curl);
	});
	return [shared](const x360::Send &send) -> x360::HttpAnswer {
		CURL *const curl = shared.get();
		if (!curl)
			return {};
		curl_easy_reset(curl);
		Sending sending = { send };
		char error[CURL_ERROR_SIZE] = "";
		set_up(curl, send.url, "http,https", send.stop, error);
		// What's sent can't be read again for another address, and it isn't for one that the user didn't choose.
		curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
		curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
		if (send.post)
			curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "POST");
		curl_easy_setopt(curl, CURLOPT_INFILESIZE_LARGE, static_cast<curl_off_t>(send.bytes));
		curl_easy_setopt(curl, CURLOPT_READFUNCTION, on_give);
		curl_easy_setopt(curl, CURLOPT_READDATA, &sending);
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_answer);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sending);
		// A computer whose disk is busy may take a while to answer that it kept it.
		curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 120L);
		// Without waiting for it to say that it may come.
		const std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(curl_slist_append(nullptr, "Expect:"), curl_slist_free_all);
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers.get());
		const CURLcode result = curl_easy_perform(curl);
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, nullptr);
		long status = 0;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
		// One that refuses may close before all of it is sent.
		if (result != CURLE_OK && status < 400) {
			xsdk_log_write("upload: %s", error[0] ? error : curl_easy_strerror(result));
			return {};
		}
		return { static_cast<int>(status), std::move(sending.body) };
	};
}
