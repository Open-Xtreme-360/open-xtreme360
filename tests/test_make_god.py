#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Packs a made-up .xex with tools/make_god.py and reads it back from the package's bytes alone, or checks the package
given with its .xex: test_make_god.py [package game.xex]."""
import hashlib
import pathlib
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent


def sha1(data):
    return hashlib.sha1(data).digest()


def check(package, xex):
    header = package.read_bytes()
    data = (package.parent / (package.name + ".data") / "Data0000").read_bytes()
    assert header[:4] == b"LIVE" and len(header) == 0xB000
    assert header[0x32C:0x340] == sha1(header[0x344:]), "the header's own hash"
    assert struct.unpack_from(">I", header, 0x344)[0] == 0x7000
    assert struct.unpack_from(">IQI", header, 0x39D) == (1, len(data), 1), "data files, size and volume type"
    assert header[0x37D:0x391] == sha1(data[:0x1000]), "the master table's hash"
    blocks = []
    position = 0x1000
    table_index = 0
    while position < len(data):
        table = data[position:position + 0x1000]
        assert sha1(table) == data[20 * table_index:20 * table_index + 20], f"table {table_index}"
        position += 0x1000
        for i in range(0xCC):
            block = data[position:position + 0x1000]
            if not block:
                break
            assert len(block) == 0x1000 and sha1(block) == table[20 * i:20 * i + 20], f"block {len(blocks)}"
            blocks.append(block)
            position += 0x1000
        table_index += 1
    assert int.from_bytes(header[0x392:0x395], "big") == len(blocks), "the block count"
    image = b"".join(blocks)
    volume = image[0x20 * 0x800:0x21 * 0x800]
    assert volume[:20] == volume[-20:] == b"MICROSOFT*XBOX*MEDIA"
    root, size = struct.unpack_from("<II", volume, 20)
    entry = image[root * 0x800:root * 0x800 + size]
    left, right, sector, length, attributes, name_length = struct.unpack_from("<HHIIBB", entry)
    assert (left, right, attributes) == (0, 0, 0x80) and entry[14:14 + name_length] == b"default.xex"
    assert image[sector * 0x800:sector * 0x800 + length] == xex, "default.xex"
    assert header[0x360:0x364].hex().upper() == package.parent.parent.name, "the title ID"
    return len(blocks), table_index


def main():
    if len(sys.argv) == 3:
        print("blocks and tables:", check(pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]).read_bytes()))
        return
    # Its size needs three tables and leaves the last block part full.
    xex = bytearray(range(256)) * 6500
    struct.pack_into(">4s4sIIII", xex, 0, b"XEX2", bytes(4), 0x1000, 0, 0, 1)
    struct.pack_into(">II", xex, 0x18, 0x00040006, 0x40)
    struct.pack_into(">IIIIBBBBI", xex, 0x40, 0, 1, 0, 0x58334754, 0, 0, 1, 1, 0)
    with tempfile.TemporaryDirectory() as folder:
        path = pathlib.Path(folder)
        (path / "game.xex").write_bytes(xex)
        made = subprocess.run([sys.executable, ROOT / "tools/make_god.py", path / "game.xex", "--name", "Teste é",
                               "--out", path / "out"], check=True, capture_output=True, text=True)
        assert check(pathlib.Path(made.stdout.strip()), bytes(xex))[1] == 3


if __name__ == "__main__":
    main()
