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
// Only the console has one; a test answers in its place.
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

// Something to send, read in pieces as they go.
struct Send {
	std::string url;
	bool post = false; // rather than PUT
	uint64_t bytes = 0;
	std::function<size_t(char *to, size_t most)> give; // 0 at its end
	const std::atomic<bool> *stop = nullptr;
};
using Push = std::function<HttpAnswer(const Send &)>;

} // namespace x360
