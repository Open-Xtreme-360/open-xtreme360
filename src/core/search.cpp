// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/search.h"

#include <algorithm>

#include "core/text.h"

namespace x360 {
namespace {

// Folded, each with a space before it, as the entries have theirs.
std::vector<std::string> split(std::string_view query)
{
	std::vector<std::string> words;
	bool inside = false;
	for (const char c : fold_text(query)) {
		if (c == ' ') {
			inside = false;
			continue;
		}
		if (!inside)
			words.emplace_back(" ");
		inside = true;
		words.back() += c;
	}
	return words;
}

} // namespace

void SearchIndex::add(std::string_view name, std::string_view tags)
{
	Entry entry = { fold_text(name), " " + fold_text(name) + " " + fold_text(tags) };
	// "Bosque: Edição" and "Rede/FTP" are words too.
	std::replace_if(entry.words.begin(), entry.words.end(), [](char c) { return c == '/' || c == '-' || c == '(' || c == ':'; }, ' ');
	entries_.push_back(std::move(entry));
}

bool SearchIndex::matches(const Entry &entry, const std::vector<std::string> &words) const
{
	return std::all_of(words.begin(), words.end(), [&](const std::string &word) { return entry.words.contains(word); });
}

std::vector<size_t> SearchIndex::find(std::string_view query) const
{
	const std::vector<std::string> words = split(query);
	if (words.empty())
		return {};
	std::vector<size_t> found[3];
	const std::string_view first = std::string_view(words[0]).substr(1);
	for (size_t i = 0; i < entries_.size(); i++) {
		if (matches(entries_[i], words))
			found[entries_[i].name.starts_with(first) ? 0 : (" " + entries_[i].name).contains(words[0]) ? 1 : 2].push_back(i);
	}
	for (int i = 1; i < 3; i++)
		found[0].insert(found[0].end(), found[i].begin(), found[i].end());
	return found[0];
}

bool SearchIndex::leads(std::string_view query, char next) const
{
	const std::vector<std::string> words = split(std::string(query) + next);
	return std::any_of(entries_.begin(), entries_.end(), [&](const Entry &entry) { return matches(entry, words); });
}

} // namespace x360
