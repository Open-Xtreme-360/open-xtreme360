// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/xbox/https.h"

#include <mutex>
#include <sys/socket.h>

#include <curl/curl.h>

#include "ui/assets.h"
#include "xsdk/log.h"

namespace {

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

int on_progress(void *user, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	const Transfer &transfer = *static_cast<const Transfer *>(user);
	return transfer.get.stop && *transfer.get.stop;
}

// Far hosts are several times faster with more room for what arrives (xsdk's guide, "Downloading").
int on_socket(void *, curl_socket_t socket, curlsocktype)
{
	const int size = 255 * 1024;
	(void)setsockopt(socket, SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
	return CURL_SOCKOPT_OK;
}

} // namespace

x360::HttpAnswer https_get(const x360::Get &get)
{
	static std::once_flag once;
	std::call_once(once, [] { (void)curl_global_init(CURL_GLOBAL_DEFAULT); });
	CURL *const curl = curl_easy_init();
	if (!curl)
		return {};
	Transfer transfer = { get, {} };
	char error[CURL_ERROR_SIZE] = "";
	const std::string_view authorities = x360::assets::certificates();
	curl_blob blob = { const_cast<char *>(authorities.data()), authorities.size(), CURL_BLOB_NOCOPY };
	curl_easy_setopt(curl, CURLOPT_URL, get.url.c_str());
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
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
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_body);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, on_progress);
	curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &transfer);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	const CURLcode result = curl_easy_perform(curl);
	long status = 0;
	double seconds = 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
	curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &seconds);
	curl_easy_cleanup(curl);
	const std::string site = get.url.substr(0, get.url.find('/', 8));
	xsdk_log_write("https: %s: %ld, %u bytes in %.1f s%s%s", site.c_str(), status, static_cast<unsigned>(transfer.body.size()), seconds,
		result == CURLE_OK ? "" : ": ", result == CURLE_OK ? "" : error[0] ? error : curl_easy_strerror(result));
	if (result != CURLE_OK)
		return {};
	return { static_cast<int>(status), std::move(transfer.body) };
}
