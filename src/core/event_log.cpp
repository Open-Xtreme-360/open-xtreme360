// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/event_log.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <unistd.h>

#include "core/file.h"

namespace x360 {
namespace {

constexpr char ABOUT[] = "Xtreme360's events, to send with a bug report. They have no addresses, passwords or profile names.\n"
						 "Os eventos do Xtreme360, para enviar ao relatar um erro. Sem endereços, senhas nem nomes de perfil.\n\n";
constexpr size_t KIND_AT = 20, WHAT_AT = KIND_AT + 6; // in a line: after the time, then after START, END or nothing
constexpr size_t READ_MAX = 4 * EventLog::BYTES_MAX;

bool is_digit(char c) { return c >= '0' && c <= '9'; }

// Where the IPv4 address that starts here ends, its port too, or at if there's none.
size_t address_end(std::string_view text, size_t at)
{
	size_t end = at;
	for (int part = 0; part < 4; part++) {
		if (part && (end >= text.size() || text[end++] != '.'))
			return at;
		const size_t from = end;
		while (end < text.size() && is_digit(text[end]))
			end++;
		if (end == from || end - from > 3)
			return at;
	}
	if (end < text.size() && text[end] == ':') {
		while (++end < text.size() && is_digit(text[end]))
			;
	}
	return end;
}

// The newest lines, whole, in so many bytes.
std::string_view newest(std::string_view lines, size_t bytes)
{
	if (lines.size() <= bytes)
		return lines;
	const size_t cut = lines.find('\n', lines.size() - bytes);
	return cut == std::string_view::npos ? std::string_view() : lines.substr(cut + 1);
}

// From the first line of the last days on. A console that lost its date writes an old one, so a line in the middle says nothing.
std::string_view recent(std::string_view lines, time_t now)
{
	const time_t since = now - EventLog::DAYS * 24 * 60 * 60;
	tm local = {};
	char first[KIND_AT + 1];
	if (!localtime_r(&since, &local) || strftime(first, sizeof first, "%Y-%m-%d %H:%M:%S ", &local) != KIND_AT)
		return lines;
	while (!lines.empty() && lines.substr(0, KIND_AT) < std::string_view(first))
		lines.remove_prefix(std::min(lines.find('\n'), lines.size() - 1) + 1);
	return lines;
}

} // namespace

std::string without_addresses(std::string_view text)
{
	constexpr char HIDDEN[] = "(address)";
	std::string shown;
	for (size_t at = 0; at < text.size();) {
		const size_t word = std::min(text.find(' ', at), text.size());
		if ((at == 0 || text[at - 1] == ' ') && text.substr(at, word - at).contains("://")) {
			shown += HIDDEN;
			at = word;
		} else if (const size_t end = is_digit(text[at]) && (at == 0 || !is_digit(text[at - 1])) ? address_end(text, at) : at; end != at) {
			shown += HIDDEN;
			at = end;
		} else {
			shown += static_cast<unsigned char>(text[at]) < ' ' ? ' ' : text[at];
			at++;
		}
	}
	return shown;
}

void EventLog::begin(std::string_view what)
{
	std::string last;
	{
		const std::lock_guard lock(mutex_);
		const std::string kept = load_file(path_, READ_MAX);
		std::string_view lines = kept;
		if (lines.starts_with(ABOUT))
			lines.remove_prefix(sizeof ABOUT - 1);
		while (lines.ends_with('\n'))
			lines.remove_suffix(1);
		const std::string_view line = lines.substr(lines.rfind('\n') + 1); // from 0 if there's only one
		if (line.size() > WHAT_AT && !line.substr(KIND_AT).starts_with("END"))
			last = line;
		const std::string still = lines.empty() ? "" : std::string(recent(lines, time(nullptr)));
		const std::string text = ABOUT + still + (still.empty() ? "" : "\n");
		bytes_ = text == kept || save_file(path_, text) ? text.size() : kept.size();
	}
	write("START", what);
	if (!last.empty())
		write("", "The last time ended with no goodbye: the console stopped, or was turned off at its button. What came last, at " + last.substr(0, KIND_AT - 1)
				+ ": " + last.substr(WHAT_AT));
}

void EventLog::write(const char *kind, std::string_view what)
{
	const time_t now = time(nullptr);
	tm local = {};
	char start[WHAT_AT + 1];
	if (!localtime_r(&now, &local))
		return;
	const size_t time_bytes = strftime(start, sizeof start, "%Y-%m-%d %H:%M:%S ", &local);
	if (time_bytes != KIND_AT)
		return;
	snprintf(start + time_bytes, sizeof start - time_bytes, "%-5s ", kind);
	const std::string line = start + without_addresses(what) + "\n";

	const std::lock_guard lock(mutex_);
	if (bytes_ + line.size() > BYTES_MAX) {
		const std::string kept = load_file(path_, READ_MAX);
		const std::string shorter = ABOUT + std::string(newest(kept, BYTES_MAX / 2));
		if (!save_file(path_, shorter))
			return;
		bytes_ = shorter.size();
	}
	FILE *const file = fopen(path_.c_str(), "ab");
	if (!file)
		return;
	if (fwrite(line.data(), 1, line.size(), file) == line.size() && fflush(file) == 0)
		(void)fsync(fileno(file));
	(void)fclose(file);
	bytes_ += line.size();
}

} // namespace x360
