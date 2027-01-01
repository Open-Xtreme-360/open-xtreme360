// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/release_notes.h"

#include <algorithm>

namespace x360 {
namespace {

constexpr size_t NOTE_BYTES_MAX = 200, GLANCE_BYTES = 72;

std::string_view take_line(std::string_view &text)
{
	const size_t end = std::min(text.find('\n'), text.size());
	std::string_view line = text.substr(0, end);
	text.remove_prefix(std::min(end + 1, text.size()));
	while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
		line.remove_suffix(1);
	return line;
}

// The text of a heading, or nothing.
std::string_view heading(std::string_view line)
{
	const size_t marks = std::min(line.find_first_not_of('#'), line.size());
	return marks && marks < line.size() && line[marks] == ' ' ? line.substr(marks + 1) : std::string_view();
}

std::string plain(std::string_view text)
{
	std::string shown;
	for (size_t i = 0; i < text.size(); i++) {
		const char c = text[i];
		// [name](address) is its name.
		if (c == ']' && i + 1 < text.size() && text[i + 1] == '(') {
			i = std::min(text.find(')', i), text.size());
			continue;
		}
		if (c == '*' || c == '`' || c == '[' || static_cast<unsigned char>(c) < ' ')
			continue;
		shown += c;
	}
	if (shown.size() > NOTE_BYTES_MAX) {
		size_t end = NOTE_BYTES_MAX;
		while (end && (static_cast<unsigned char>(shown[end]) & 0xC0) == 0x80)
			end--;
		shown.resize(end);
	}
	return shown;
}

std::string at_a_glance(std::string_view text)
{
	std::string all = plain(text);
	const size_t end = text.starts_with("**") ? text.find("**", 2) : std::string_view::npos;
	if (all.size() <= GLANCE_BYTES || end == std::string_view::npos)
		return all;
	std::string start = plain(text.substr(2, end - 2));
	while (!start.empty() && (start.back() == ':' || start.back() == '.' || start.back() == ' '))
		start.pop_back();
	return start.empty() ? all : start;
}

} // namespace

std::vector<std::string> release_notes(std::string_view markdown, std::string_view language_name)
{
	for (std::string_view rest = markdown; !rest.empty();) {
		if (const std::string_view name = heading(take_line(rest)); !name.empty() && language_name.starts_with(name)) {
			markdown = rest;
			break;
		}
	}
	std::vector<std::string> notes;
	while (!markdown.empty() && notes.size() < NOTES_MAX) {
		const std::string_view line = take_line(markdown);
		if (line.starts_with("- ") || line.starts_with("* ")) {
			if (std::string note = at_a_glance(line.substr(2)); !note.empty())
				notes.push_back(std::move(note));
		} else if (!notes.empty() && !heading(line).empty()) {
			break;
		}
	}
	return notes;
}

} // namespace x360
