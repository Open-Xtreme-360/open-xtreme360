// SPDX-License-Identifier: GPL-3.0-or-later
// Reads a game's files through plugin/network_reader.c from a server that tests/test_network.py runs, as a game would, and
// compares them with the ones it has.
#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <netinet/tcp.h>
#include <poll.h>
#include <random>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

#include "../plugin/network_reader.h"
#include "core/network_list.h"

namespace {

std::mutex mutex, changes_mutex;
std::condition_variable changed;

int failures = 0;
void check(bool good, const std::string &what)
{
	if (!good) {
		printf("failed: %s\n", what.c_str());
		failures++;
	}
}

} // namespace

extern "C" {
void os_lock(void) { mutex.lock(); }
void os_unlock(void) { mutex.unlock(); }
void os_changed(void) { changed.notify_all(); }
void os_wait_change(uint32_t milliseconds)
{
	std::unique_lock lock(changes_mutex);
	changed.wait_for(lock, std::chrono::milliseconds(milliseconds));
}
void os_sleep(uint32_t milliseconds) { std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); }
uint32_t os_milliseconds(void)
{
	return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
void os_log(const char *format, ...)
{
	va_list values;
	va_start(values, format);
	vprintf(format, values);
	va_end(values);
	putchar('\n');
}
int net_open(uint32_t address, uint32_t port)
{
	const int connection = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
	const int on = 1;
	setsockopt(connection, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
	sockaddr_in to = {};
	to.sin_family = AF_INET;
	to.sin_port = htons(static_cast<uint16_t>(port));
	to.sin_addr.s_addr = address;
	if (connect(connection, reinterpret_cast<sockaddr *>(&to), sizeof to) != 0 && errno != EINPROGRESS) {
		close(connection);
		return NET_ERROR;
	}
	return connection;
}
bool net_ready(int connection, bool to_send, uint32_t milliseconds)
{
	pollfd one = { connection, static_cast<short>(to_send ? POLLOUT : POLLIN), 0 };
	return poll(&one, 1, static_cast<int>(milliseconds)) == 1 && !(one.revents & POLLERR);
}
int net_send(int connection, const void *data, uint32_t bytes)
{
	const ssize_t sent = send(connection, data, bytes, MSG_NOSIGNAL);
	return sent >= 0 ? static_cast<int>(sent) : errno == EAGAIN ? NET_LATER : NET_ERROR;
}
int net_receive(int connection, void *data, uint32_t bytes)
{
	const ssize_t came = recv(connection, data, bytes, 0);
	return came >= 0 ? static_cast<int>(came) : errno == EAGAIN ? NET_LATER : NET_ERROR;
}
void net_close(int connection) { close(connection); }
}

int main(int count, char **values)
{
	using namespace x360;
	if (count != 3)
		return 2;
	const std::filesystem::path folder = values[1];
	const auto place = network_place(values[2]);
	check(place.has_value(), "the address");
	check(!network_place("https://a/") && !network_place("http:///") && !network_place("http://a:99999/"), "addresses it can't use");
	const auto other = network_place("http://me:a%20b@home/games");
	check(other && other->host == "home" && other->port == 80 && other->folder == "/games/" && other->headers == "Host: home\r\nAuthorization: Basic bWU6YSBi\r\n", "an account");

	std::vector<ServerFile> files;
	std::vector<std::string> contents;
	for (const auto &one : std::filesystem::recursive_directory_iterator(folder)) {
		if (!one.is_regular_file())
			continue;
		files.push_back({ std::filesystem::relative(one.path(), folder).generic_string(), one.file_size(), {} });
		std::ifstream in(one.path(), std::ios::binary);
		contents.emplace_back(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}
	const std::string list = network_list(files);
	check(list_good(list.data(), static_cast<uint32_t>(list.size())), "the list");
	check(!list_good(list.data(), static_cast<uint32_t>(list.size() - 1)) && !list_good(list.data(), 3), "a list cut short");
	std::vector<const XtremenetEntry *> entries;
	const auto find = [&](std::string path) { return list_find(list.data(), nullptr, path.data(), static_cast<uint32_t>(path.size())); };
	for (size_t i = 0; i < files.size(); i++) {
		std::string path = files[i].path;
		for (char &c : path)
			c = c == '/' ? '\\' : static_cast<char>(toupper(c));
		const XtremenetEntry *const entry = find(path);
		check(entry && !entry->folder && entry->bytes == files[i].bytes, "finding " + files[i].path);
		if (!entry)
			return 1;
		entries.push_back(entry);
	}
	check(find("") && find("")->folder && find("Games\\")->folder && !find("Games/none") && !find("Games/Big Game/default.xex/x"), "folders, and what isn't there");
	const XtremenetEntry *const games = find("Games");
	check(list_find(list.data(), games, "big game", 8) == find("games/BIG GAME"), "from a folder on");
	check(name_matches("*.X?X", 5, "default.xex", 11) && !name_matches("*.bin", 5, "default.xex", 11) && name_matches("*", 1, "a", 1), "patterns");

	static XtremenetLink link = {};
	link.address = inet_addr(place->host.c_str());
	link.port = place->port;
	snprintf(link.folder, sizeof link.folder, "%s", place->folder.c_str());
	snprintf(link.headers, sizeof link.headers, "%s", place->headers.c_str());
	std::vector<uint8_t> pool(64 * NETWORK_BLOCK);
	reader_start(&link, list.data(), pool.data(), static_cast<uint32_t>(pool.size()));

	// A worker that the game waits for, and the others, that bring what's ahead.
	std::atomic<bool> ending = false;
	std::atomic<uint32_t> wrong = 0, read = 0;
	std::vector<std::thread> ahead;
	for (int worker = 1; worker < NETWORK_WORKERS; worker++) {
		ahead.emplace_back([&ending, worker] {
			while (!ending) {
				if (!reader_ahead(worker))
					os_sleep(1);
			}
		});
	}
	std::mt19937 random(5);
	const auto compare = [&](size_t file, uint64_t offset, uint32_t bytes) {
		std::vector<uint8_t> buffer(bytes);
		if (!reader_try(entries[file], offset, buffer.data(), bytes) && !reader_read(0, entries[file], offset, buffer.data(), bytes, nullptr, nullptr))
			wrong++;
		else if (memcmp(buffer.data(), contents[file].data() + offset, bytes) != 0)
			wrong++;
		read++;
	};
	for (size_t i = 0; i < files.size(); i++) {
		for (const uint32_t size : { 3000u, 65536u, 300000u }) {
			for (uint64_t at = 0; at < files[i].bytes; at += size)
				compare(i, at, static_cast<uint32_t>(std::min<uint64_t>(size, files[i].bytes - at)));
		}
	}
	const uint32_t in_order = read, quick = link.quick_reads;
	for (int i = 0; i < 1500; i++) {
		const size_t file = random() % files.size();
		if (!files[file].bytes)
			continue;
		const uint64_t at = random() % files[file].bytes;
		compare(file, at, static_cast<uint32_t>(std::min<uint64_t>(1 + random() % (i % 9 ? 20000 : 600000), files[file].bytes - at)));
	}
	check(wrong == 0, std::to_string(wrong) + " of " + std::to_string(read) + " reads were wrong");
	check(quick * 2 > in_order, "what's ahead wasn't there: " + std::to_string(quick) + " of " + std::to_string(in_order));
	printf("%u reads, %u from memory, %u fetches, %u connections, %u slow, longest %u ms\n", link.reads, link.quick_reads, link.fetches, link.connections,
		link.slow_reads, link.longest_ms);
	// Stopping lets go of a read at once.
	link.port = 1;
	reader_close(0);
	std::thread stops([] { os_sleep(300); reader_stop(); });
	std::vector<uint8_t> buffer(1000);
	size_t largest = 0;
	for (size_t i = 0; i < files.size(); i++)
		largest = files[i].bytes > files[largest].bytes ? i : largest;
	ending = true;
	for (std::thread &one : ahead)
		one.join();
	reader_start(&link, list.data(), pool.data(), static_cast<uint32_t>(pool.size()));
	check(!reader_read(0, entries[largest], 0, buffer.data(), 1000, nullptr, nullptr), "a read with no server");
	stops.join();
	for (int worker = 0; worker < NETWORK_WORKERS; worker++)
		reader_close(worker);
	return failures ? 1 : 0;
}
