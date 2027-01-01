// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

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

// A file, or the rest of it, given in pieces as they come.
struct Stream {
	std::string url;
	uint64_t from = 0; // where to begin
	std::function<bool(std::string_view)> take; // false ends it
	const std::atomic<bool> *stop = nullptr;
};
struct StreamEnd {
	int status = 0;     // 0 if there was no answer
	bool whole = false; // it came to its end
};
using Pull = std::function<StreamEnd(const Stream &)>;

// Gets a file over plain HTTP, for what's public and checked before it's used. Setting stop from another thread ends it.
HttpAnswer http_get(const std::string &host, uint16_t port, const std::string &path, size_t bytes_max, const std::atomic<bool> *stop = nullptr);

} // namespace x360
