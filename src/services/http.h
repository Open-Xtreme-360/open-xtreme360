// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace x360 {

struct HttpAnswer {
	int status = 0; // 0 if there was no answer, or not a whole one
	std::string body;
};

struct Get {
	std::string url;
	size_t bytes_max = 0; // past this it fails
	const std::atomic<bool> *stop = nullptr;     // set from another thread to end it
	std::atomic<uint64_t> *received = nullptr; // how much has come so far
};
// Over HTTPS, which only the console has; a test answers in its place.
using Fetch = std::function<HttpAnswer(const Get &)>;

// Gets a file over plain HTTP, for what's public and checked before it's used. Setting stop from another thread ends it.
HttpAnswer http_get(const std::string &host, uint16_t port, const std::string &path, size_t bytes_max, const std::atomic<bool> *stop = nullptr);

} // namespace x360
