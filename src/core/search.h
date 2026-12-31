// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace x360 {

// Finds things by the start of the words in their name or tags, whatever the case and accents.
class SearchIndex {
public:
	void clear() { entries_.clear(); }
	// tags are other words that find it, such as "gamesir" for the controllers.
	void add(std::string_view name, std::string_view tags);
	size_t size() const { return entries_.size(); }

	// The places, in the order they were added, of what has every word of the query: first the names that start with it,
	// then those with a word that does, then those only the tags match. Nothing for an empty query.
	std::vector<size_t> find(std::string_view query) const;
	// Whether anything would still be found with this typed after the query.
	bool leads(std::string_view query, char next) const;

private:
	struct Entry {
		std::string name; // folded
		std::string words; // folded, the name's and the tags', each after a space
	};
	bool matches(const Entry &entry, const std::vector<std::string> &words) const;

	std::vector<Entry> entries_;
};

} // namespace x360
