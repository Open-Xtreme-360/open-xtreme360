// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace x360 {

struct HttpAnswer {
	int status = 0; // 0 if there was no answer, or not a whole one
	std::string body;
};

// Gets a file over plain HTTP, for what's public and checked before it's used. Setting stop from another thread ends it.
HttpAnswer http_get(const std::string &host, uint16_t port, const std::string &path, size_t bytes_max, const std::atomic<bool> *stop = nullptr);

} // namespace x360
