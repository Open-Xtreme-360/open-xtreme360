// SPDX-License-Identifier: GPL-3.0-or-later
// What the MCP server is told, in JSON.
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/shelf.h"
#include "services/downloads.h"

namespace x360 {

std::string downloads_json(const std::vector<Download> &downloads);
// The first games on the user's servers that go with what's being looked for, and how many there are.
std::string found_json(const Shelf &shelf, std::string_view query);

// A settings file with one of its values changed: a name such as "games.layout", and a value in JSON. Empty if there's no
// such value, or it's of another kind.
std::string with_value(const std::string &json, std::string_view name, const std::string &value);
// {"error": why}
std::string refusal(const char *why);

} // namespace x360
