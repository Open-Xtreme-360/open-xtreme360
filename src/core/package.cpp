// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/package.h"

namespace x360 {
namespace {

constexpr uint32_t MAGIC_CON = 0x434F4E20;
constexpr uint32_t MAGIC_LIVE = 0x4C495645;
constexpr uint32_t MAGIC_PIRS = 0x50495253;

constexpr size_t CONTENT_TYPE = 0x344;
constexpr size_t CONTENT_SIZE = 0x34C;
constexpr size_t MEDIA_ID = 0x354;
constexpr size_t TITLE_ID = 0x360;
constexpr size_t DISC = 0x366;
constexpr size_t DISC_COUNT = 0x367;
constexpr size_t DATA_FILES_SIZE = 0x3A1;
constexpr size_t DISPLAY_NAMES = 0x411;
constexpr size_t DISPLAY_NAME_BYTES = 0x100;
constexpr size_t DISPLAY_NAME_LANGUAGES = 9;
constexpr size_t TITLE_NAME = 0x1691;
constexpr size_t TITLE_NAME_BYTES = 0x80;
constexpr size_t THUMBNAIL_SIZE = 0x1712;
constexpr size_t TITLE_THUMBNAIL_SIZE = 0x1716;
constexpr size_t THUMBNAIL = 0x171A;
constexpr size_t TITLE_THUMBNAIL = 0x571A;
constexpr size_t THUMBNAIL_BYTES_MAX = 0x4000;

void append_utf8(std::string &out, uint32_t c)
{
	if (c < 0x80) {
		out += static_cast<char>(c);
	} else if (c < 0x800) {
		out += static_cast<char>(0xC0 | c >> 6);
		out += static_cast<char>(0x80 | (c & 0x3F));
	} else if (c < 0x10000) {
		out += static_cast<char>(0xE0 | c >> 12);
		out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
		out += static_cast<char>(0x80 | (c & 0x3F));
	} else {
		out += static_cast<char>(0xF0 | c >> 18);
		out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
		out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
		out += static_cast<char>(0x80 | (c & 0x3F));
	}
}

// Big-endian UTF-16 up to its terminator or the field's end. Control characters and lone surrogates are dropped, so
// a damaged header can't put them on screen.
std::string read_text(Bytes data, size_t offset, size_t bytes)
{
	std::string text;
	for (size_t i = 0; i + 1 < bytes; i += 2) {
		uint32_t c = be16(data, offset + i);
		if (c == 0)
			break;
		if (c >= 0xD800 && c < 0xDC00 && i + 3 < bytes) {
			const uint32_t low = be16(data, offset + i + 2);
			if (low < 0xDC00 || low > 0xDFFF)
				continue;
			c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
			i += 2;
		} else if (c >= 0xD800 && c <= 0xDFFF) {
			continue;
		}
		if (c >= 0x20 && c != 0x7F)
			append_utf8(text, c);
	}
	return text;
}

Bytes read_png(Bytes data, size_t size_offset, size_t offset)
{
	constexpr uint32_t PNG = 0x89504E47;
	const size_t size = be32(data, size_offset);
	if (size < 8 || size > THUMBNAIL_BYTES_MAX || !has(data, offset, size) || be32(data, offset) != PNG)
		return {};
	return data.subspan(offset, size);
}

} // namespace

std::optional<PackageInfo> read_package(Bytes data)
{
	// The names end before the thumbnails, which may be cut short without losing the game.
	if (!has(data, 0, THUMBNAIL))
		return std::nullopt;
	const uint32_t magic = be32(data, 0);
	if (magic != MAGIC_CON && magic != MAGIC_LIVE && magic != MAGIC_PIRS)
		return std::nullopt;

	PackageInfo info{
		.content_type = be32(data, CONTENT_TYPE),
		.title_id = be32(data, TITLE_ID),
		.media_id = be32(data, MEDIA_ID),
		.disc = data[DISC],
		.disc_count = data[DISC_COUNT],
		.size_bytes = be64(data, CONTENT_SIZE) + be64(data, DATA_FILES_SIZE),
		.name = {},
		.title_name = read_text(data, TITLE_NAME, TITLE_NAME_BYTES),
		.thumbnail = read_png(data, THUMBNAIL_SIZE, THUMBNAIL),
	};
	for (size_t i = 0; i < DISPLAY_NAME_LANGUAGES && info.name.empty(); i++)
		info.name = read_text(data, DISPLAY_NAMES + i * DISPLAY_NAME_BYTES, DISPLAY_NAME_BYTES);
	if (info.thumbnail.empty())
		info.thumbnail = read_png(data, TITLE_THUMBNAIL_SIZE, TITLE_THUMBNAIL);
	return info;
}

} // namespace x360
