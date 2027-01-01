#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes src/pad/models.inc, the names of controllers by USB vendor and product, from the table in Linux's xpad.c.

Usage: tools/make_models.py path/to/xpad.c > src/pad/models.inc
"""
import re
import sys

# What xpad.c doesn't have, or calls by another name.
OURS = {
    (0x045E, 0x0000): "Xbox 360", # any wireless one, which doesn't say its model
    (0x045E, 0x028E): "Xbox 360",
    (0x045E, 0x02D1): "Xbox One",
    (0x045E, 0x02DD): "Xbox One",
    (0x045E, 0x02E3): "Xbox One Elite",
    (0x045E, 0x02EA): "Xbox One S",
    (0x045E, 0x0B00): "Xbox Elite 2",
    (0x045E, 0x0B0A): "Xbox Adaptive Controller",
    (0x045E, 0x0B12): "Xbox Series X|S",
    # Those the controllers plug-in drives.
    (0x054C, 0x0268): "PlayStation 3",
    (0x054C, 0x05C4): "PlayStation 4",
    (0x054C, 0x09CC): "PlayStation 4",
    (0x054C, 0x0CE6): "PlayStation 5",
    (0x054C, 0x0DF2): "PlayStation 5 Edge",
    (0x057E, 0x2009): "Switch Pro",
    (0x3537, 0x103E): "GameSir Supernova",
    # One number for both, by reports from their owners.
    (0x3537, 0x1093): "GameSir Tegenaria Lite / T3 Lite",
}
# For a model that isn't in the list; product 0xFFFF stands for any.
MAKERS = {
    0x044F: "Thrustmaster", 0x046D: "Logitech", 0x0738: "Mad Catz", 0x0E6F: "PDP", 0x0F0D: "Hori", 0x1038: "SteelSeries",
    0x146B: "Nacon", 0x1532: "Razer", 0x20D6: "PowerA", 0x24C6: "PowerA", 0x2563: "ShanWan", 0x2DC8: "8BitDo", 0x3285: "Nacon",
    0x3537: "GameSir", 0x37D7: "Flydigi", 0x413D: "Black Shark",
}

# The games and brands some were sold with, which say nothing of the controller.
SOLD_WITH = re.compile(r"\(SFIV\)|- Chun Li|\b(Microsoft|ELDEN RING EDITION|Super SFIV|Street Fighter IV|SFxT|MVC2|DOA4|Mortal ?Kombat( Klassic)?|Marvel|Battlefield One"
    r"|Call Of Duty|Guitar Hero|Rock Band|SoulCaliber|SOULCALIBUR V)(?![a-z])", re.IGNORECASE)

ROW = re.compile(r'^\s*\{ (0x[0-9a-fA-F]{4}), (0x[0-9a-fA-F]{4}), "([^"]+)",.*XTYPE_(XBOX360W?|XBOXONE)\b')


def plain(name):
    return " ".join(SOLD_WITH.sub("", name.replace("X-Box", "Xbox")).split())


models = {(vendor, 0xFFFF): name for vendor, name in MAKERS.items()}
with open(sys.argv[1], encoding="utf-8") as source:
    for line in source:
        if row := ROW.match(line):
            models[int(row[1], 16), int(row[2], 16)] = plain(row[3])
models.update(OURS)
print("// SPDX-License-Identifier: GPL-2.0-or-later")
print("// Origin: https://github.com/torvalds/linux/blob/master/drivers/input/joystick/xpad.c (GPL-2.0-or-later)")
print("// Made by tools/make_models.py. In order.")
for (vendor, product), name in sorted(models.items()):
    print(f'{{ 0x{vendor:04X}{product:04X}, "{name}" }},')
