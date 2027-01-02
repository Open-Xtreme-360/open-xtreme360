// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/drive_health.h"

#include <algorithm>
#include <numeric>

namespace x360 {
namespace {

constexpr size_t ATTRIBUTES = 30, ATTRIBUTE_BYTES = 12, FIRST = 2;
constexpr uint8_t MOVED = 5, HOURS = 9, DEGREES_AIRFLOW = 190, DEGREES = 194, PENDING = 197, UNCORRECTABLE = 198;

uint8_t byte(std::string_view data, size_t at) { return static_cast<uint8_t>(data[at]); }

// All of the sector's bytes add up to nothing.
bool adds_up(std::string_view sector)
{
	return sector.size() == SMART_BYTES && std::any_of(sector.begin(), sector.end(), [](char c) { return c != 0; })
		&& static_cast<uint8_t>(std::accumulate(sector.begin(), sector.end(), 0u, [](unsigned sum, char c) { return sum + static_cast<uint8_t>(c); })) == 0;
}

} // namespace

std::optional<std::string> parse_identity(std::string_view identity)
{
	constexpr size_t MODEL = 27 * 2, MODEL_BYTES = 40, SUPPORTS = 82 * 2, ENABLED = 85 * 2;
	if (identity.size() != SMART_BYTES || !(byte(identity, SUPPORTS) & 1) || !(byte(identity, ENABLED) & 1))
		return std::nullopt;
	// Each word has its two letters the other way round.
	std::string model;
	for (size_t i = 0; i < MODEL_BYTES; i++) {
		const char c = identity[MODEL + (i ^ 1)];
		if (c && (c < ' ' || c > '~'))
			return std::nullopt;
		model += c ? c : ' ';
	}
	model.erase(0, std::min(model.find_first_not_of(' '), model.size()));
	model.erase(model.find_last_not_of(' ') + 1);
	return model.empty() ? std::nullopt : std::optional(model);
}

std::optional<DriveHealth> parse_health(std::string_view data, std::string_view thresholds, bool fails)
{
	if (!adds_up(data))
		return std::nullopt;
	DriveHealth health;
	const bool limits = adds_up(thresholds);
	for (size_t i = 0; i < ATTRIBUTES; i++) {
		const size_t at = FIRST + i * ATTRIBUTE_BYTES;
		const uint8_t id = byte(data, at);
		if (!id)
			continue;
		// Six bytes, of which the makers fill the higher ones with other counts of theirs.
		const uint32_t raw = byte(data, at + 5) | byte(data, at + 6) << 8 | byte(data, at + 7) << 16 | static_cast<uint32_t>(byte(data, at + 8)) << 24;
		switch (id) {
		case MOVED: health.moved_sectors = raw; break;
		case PENDING:
		case UNCORRECTABLE: health.unreadable_sectors = std::max(health.unreadable_sectors, raw); break; // the same ones, often
		case HOURS: health.hours = raw & 0xFFFFFF; break;
		case DEGREES:
		case DEGREES_AIRFLOW:
			if (const int degrees = raw & 0xFF; degrees > 0 && degrees < 100 && (id == DEGREES || !health.degrees))
				health.degrees = degrees;
			break;
		default: break;
		}
		// Only those that the maker says foretell a failure.
		const bool foretells = byte(data, at + 1) & 1;
		const uint8_t value = byte(data, at + 3);
		for (size_t j = 0; limits && foretells && j < ATTRIBUTES; j++) {
			const size_t limit = FIRST + j * ATTRIBUTE_BYTES;
			fails |= byte(thresholds, limit) == id && byte(thresholds, limit + 1) && value && value <= byte(thresholds, limit + 1);
		}
	}
	health.state = fails ? DriveHealth::Failing : health.moved_sectors || health.unreadable_sectors ? DriveHealth::Worn : DriveHealth::Good;
	return health;
}

} // namespace x360
