#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Packs one .xex as a Games on Demand package, which the console's own menu lists and XAM mounts.

  make_god.py game.xex --name "The game" [--icon icon.png] --out <folder>

writes <folder>/<title id>/00007000/<media id> and its .data folder, to go in Content/0000000000000000 on the HD. The
package isn't signed, so only an RGH or JTAG console takes it. The layout is as iso2god-rs (MIT) writes it.
"""
import argparse
import hashlib
import pathlib
import struct

SECTOR = 0x800
BLOCK = 0x1000
BLOCKS_PER_TABLE = 0xCC
TABLES_PER_FILE = 0xCB
HEADER_BYTES = 0xB000
CONTENT_TYPE = 0x7000
EXECUTION_INFO = 0x00040006
ICON_BYTES_MAX = 0x3D00
VOLUME_SECTOR = 0x20
ROOT_SECTOR = 0x21
FILE_SECTOR = 0x22
MAGIC = b"MICROSOFT*XBOX*MEDIA"  # what the console looks for in a disc image


def sha1(data):
    return hashlib.sha1(data).digest()


def execution_info(xex):
    """The media ID, title ID, platform, executable type, disc and disc count, 24 bytes with the versions between."""
    if xex[:4] != b"XEX2":
        raise SystemExit("not a .xex")
    count = struct.unpack_from(">I", xex, 0x14)[0]
    for i in range(count):
        key, value = struct.unpack_from(">II", xex, 0x18 + 8 * i)
        if key == EXECUTION_INFO:
            return xex[value:value + 24]
    raise SystemExit("the .xex has no title ID")


def disc_image(xex):
    """A disc image with the .xex as its only file, default.xex."""
    volume = bytearray(SECTOR)
    volume[:0x14] = MAGIC
    struct.pack_into("<II", volume, 0x14, ROOT_SECTOR, SECTOR)
    volume[SECTOR - len(MAGIC):] = MAGIC
    name = b"default.xex"
    entry = struct.pack("<HHIIBB", 0, 0, FILE_SECTOR, len(xex), 0x80, len(name)) + name
    image = bytes(VOLUME_SECTOR * SECTOR) + volume + entry.ljust(SECTOR, b"\xff") + xex
    return image + bytes(-len(image) % BLOCK)


def data_file(image):
    """The blocks, each table's worth after their hashes, and the tables' own hashes before all."""
    tables = []
    body = bytearray()
    for start in range(0, len(image), BLOCK * BLOCKS_PER_TABLE):
        blocks = image[start:start + BLOCK * BLOCKS_PER_TABLE]
        table = b"".join(sha1(blocks[i:i + BLOCK]) for i in range(0, len(blocks), BLOCK)).ljust(BLOCK, b"\0")
        tables.append(sha1(table))
        body += table + blocks
    if len(tables) > TABLES_PER_FILE:
        raise SystemExit("the .xex is too big for one data file")
    master = b"".join(tables).ljust(BLOCK, b"\0")
    return master + body, sha1(master)


def text(header, offset, characters, value):
    data = value.encode("utf-16-be")[:2 * (characters - 1)]
    header[offset:offset + len(data)] = data


def package_header(info, name, icon, blocks, data_bytes, root_hash):
    header = bytearray(HEADER_BYTES)
    header[:4] = b"LIVE"
    header[0x22C:0x234] = b"\xff" * 8  # licensed to anyone
    struct.pack_into(">I", header, 0x340, 0xAD0E)
    struct.pack_into(">II", header, 0x344, CONTENT_TYPE, 2)
    header[0x354:0x358] = info[0:4]  # media ID
    header[0x360:0x368] = info[12:20]  # title ID, platform, executable type, disc, discs
    header[0x379:0x37D] = bytes.fromhex("24050511")
    header[0x37D:0x391] = root_hash
    header[0x392:0x395] = blocks.to_bytes(3, "big")
    struct.pack_into(">IQI", header, 0x39D, 1, data_bytes, 1)  # data files, their size, and the SVOD kind of volume
    text(header, 0x411, 0x80, name)
    text(header, 0x1691, 0x40, name)
    struct.pack_into(">II", header, 0x1712, len(icon), len(icon))
    header[0x171A:0x171A + len(icon)] = icon
    header[0x571A:0x571A + len(icon)] = icon
    header[0x32C:0x340] = sha1(header[0x344:])
    return header


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("xex", type=pathlib.Path)
    parser.add_argument("--name", required=True)
    parser.add_argument("--icon", type=pathlib.Path, help="a 64x64 PNG")
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("--image", type=pathlib.Path, help="also write the disc image here")
    args = parser.parse_args()
    xex = args.xex.read_bytes()
    icon = args.icon.read_bytes() if args.icon else b""
    if len(icon) > ICON_BYTES_MAX:
        raise SystemExit("the icon is over 15 KB")
    info = execution_info(xex)
    image = disc_image(xex)
    if args.image:
        args.image.write_bytes(image)
    data, root_hash = data_file(image)
    folder = args.out / info[12:16].hex().upper() / f"{CONTENT_TYPE:08X}"
    package = folder / info[0:4].hex().upper()
    data_folder = package.with_name(package.name + ".data")
    data_folder.mkdir(parents=True, exist_ok=True)
    (data_folder / "Data0000").write_bytes(data)
    package.write_bytes(package_header(info, args.name, icon, len(image) // BLOCK, len(data), root_hash))
    print(package)


if __name__ == "__main__":
    main()
