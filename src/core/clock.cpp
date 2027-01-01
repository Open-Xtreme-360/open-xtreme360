// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/clock.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace x360 {
namespace {

constexpr int ZONES[] = { -720, -660, -600, -570, -540, -480, -420, -360, -300, -240, -210, -180, -120, -60, 0, 60, 120, 180, 210, 240, 270, 300, 330,
	345, 360, 390, 420, 480, 525, 540, 570, 600, 630, 660, 720, 765, 780, 840 };
// 2026-12-01: this was written after it.
constexpr int64_t EARLIEST = 1796083200;
constexpr int64_t FROM_1900_TO_1970 = 2208988800, ERA = int64_t{ 1 } << 32;
constexpr size_t ORIGINATE = 24, TRANSMIT = 40;

} // namespace

TimePacket time_question(uint64_t mark)
{
	TimePacket packet = {};
	packet[0] = 4 << 3 | 3; // version 4, from a client
	for (size_t i = 0; i < 8; i++)
		packet[TRANSMIT + i] = static_cast<uint8_t>(mark >> (56 - 8 * i));
	return packet;
}

std::optional<int64_t> read_time(Bytes answer, uint64_t mark)
{
	if (answer.size() < TIME_PACKET_BYTES)
		return std::nullopt;
	const uint8_t alarm = answer[0] >> 6, mode = answer[0] & 7, stratum = answer[1];
	if (alarm == 3 || mode != 4 || stratum == 0 || stratum > 15)
		return std::nullopt;
	const TimePacket question = time_question(mark);
	if (!std::equal(question.begin() + TRANSMIT, question.end(), answer.begin() + ORIGINATE))
		return std::nullopt;
	int64_t seconds = 0;
	for (size_t i = 0; i < 4; i++)
		seconds = seconds << 8 | answer[TRANSMIT + i];
	seconds -= FROM_1900_TO_1970;
	// The count starts over in 2036.
	if (seconds < EARLIEST)
		seconds += ERA;
	constexpr int64_t FAR = int64_t{ 50 } * 365 * 24 * 3600;
	if (seconds > EARLIEST + FAR)
		return std::nullopt;
	return seconds;
}

std::span<const int> time_zones() { return ZONES; }

bool is_time_zone(int minutes) { return std::find(std::begin(ZONES), std::end(ZONES), minutes) != std::end(ZONES); }

std::string time_zone_name(int minutes)
{
	char text[16];
	snprintf(text, sizeof text, "UTC%c%02d:%02d", minutes < 0 ? '-' : '+', std::abs(minutes) / 60, std::abs(minutes) % 60);
	return text;
}

std::string time_zone_posix(int minutes)
{
	// POSIX counts westward, and newlib takes no name shorter than 3 letters.
	char text[32];
	snprintf(text, sizeof text, "<UTC>%c%d:%02d", minutes < 0 ? '+' : '-', std::abs(minutes) / 60, std::abs(minutes) % 60);
	return text;
}

} // namespace x360
