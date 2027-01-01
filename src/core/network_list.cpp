// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/network_list.h"

#include <algorithm>
#include <cstdlib>
#include <map>

#include "play/network_link.h"

namespace x360 {
namespace {

char small(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

// As network_reader.c looks for them.
struct Before {
	bool operator()(const std::string &a, const std::string &b) const
	{
		return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
			[](char x, char y) { return static_cast<unsigned char>(small(x)) < static_cast<unsigned char>(small(y)); });
	}
};

struct Node {
	uint64_t bytes = 0;
	bool folder = true;
	std::map<std::string, Node, Before> inside = {};
};

std::string base64(std::string_view text)
{
	constexpr char LETTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string coded;
	for (size_t i = 0; i < text.size(); i += 3) {
		uint32_t three = 0;
		for (size_t j = 0; j < 3; j++)
			three = three << 8 | (i + j < text.size() ? static_cast<uint8_t>(text[i + j]) : 0);
		for (size_t j = 0; j < 4; j++)
			coded += i + j > text.size() ? '=' : LETTERS[three >> (18 - 6 * j) & 63];
	}
	return coded;
}

// As it's written in an address, with %20 and the like.
std::string plain(std::string_view text)
{
	std::string result;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '%' && i + 2 < text.size()) {
			result += static_cast<char>(strtoul(std::string(text.substr(i + 1, 2)).c_str(), nullptr, 16));
			i += 2;
		} else {
			result += text[i];
		}
	}
	return result;
}

} // namespace

std::string network_list(const std::vector<ServerFile> &files)
{
	Node root;
	for (const ServerFile &file : files) {
		Node *at = &root;
		for (size_t from = 0; from <= file.path.size();) {
			const size_t end = std::min(file.path.find('/', from), file.path.size());
			at = &at->inside[file.path.substr(from, end - from)];
			from = end + 1;
		}
		at->folder = false;
		at->bytes = file.bytes;
	}
	// Folder by folder, so that what's in each is together.
	std::vector<const Node *> nodes = { &root };
	std::vector<XtremenetEntry> entries = { { 0, 0, 0, 0, 0, 0, 1 } };
	std::string names;
	uint32_t blocks = 0;
	for (size_t i = 0; i < nodes.size(); i++) {
		if (!nodes[i]->folder) {
			entries[i].first = blocks;
			blocks += static_cast<uint32_t>((nodes[i]->bytes + XTREMENET_BLOCK - 1) / XTREMENET_BLOCK);
			continue;
		}
		entries[i].first = static_cast<uint32_t>(nodes.size());
		entries[i].count = static_cast<uint32_t>(nodes[i]->inside.size());
		for (const auto &[name, node] : nodes[i]->inside) {
			nodes.push_back(&node);
			entries.push_back({ node.bytes, static_cast<uint32_t>(names.size()), static_cast<uint32_t>(name.size()), static_cast<uint32_t>(i), 0, 0, node.folder });
			names += name;
		}
	}
	const XtremenetList head = { XTREMENET_LIST_MAGIC, static_cast<uint32_t>(entries.size()), static_cast<uint32_t>(names.size()), blocks };
	std::string list(reinterpret_cast<const char *>(&head), sizeof head);
	list.append(reinterpret_cast<const char *>(entries.data()), entries.size() * sizeof(XtremenetEntry));
	return list + names;
}

std::optional<NetworkPlace> network_place(const std::string &url)
{
	constexpr std::string_view SCHEME = "http://";
	if (!url.starts_with(SCHEME))
		return std::nullopt;
	const size_t slash = std::min(url.find('/', SCHEME.size()), url.size());
	std::string host = url.substr(SCHEME.size(), slash - SCHEME.size());
	NetworkPlace place;
	place.folder = slash < url.size() ? url.substr(slash) : "/";
	if (!place.folder.ends_with('/'))
		place.folder += '/';
	const size_t at = host.rfind('@');
	const std::string account = at == std::string::npos ? "" : host.substr(0, at);
	if (at != std::string::npos)
		host.erase(0, at + 1);
	place.headers = "Host: " + host + "\r\n";
	if (!account.empty())
		place.headers += "Authorization: Basic " + base64(plain(account)) + "\r\n";
	if (const size_t colon = host.find(':'); colon != std::string::npos) {
		const unsigned long port = strtoul(host.c_str() + colon + 1, nullptr, 10);
		if (!port || port > 0xFFFF)
			return std::nullopt;
		place.port = static_cast<uint16_t>(port);
		host.erase(colon);
	}
	place.host = host;
	if (host.empty() || place.folder.size() >= XTREMENET_PATH_BYTES || place.headers.size() >= XTREMENET_HEADERS_BYTES)
		return std::nullopt;
	return place;
}

} // namespace x360
