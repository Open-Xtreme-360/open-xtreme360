#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draws the cover and the background of our plug-ins, all in one style, into each one's assets folder.

No words in them, as the launcher writes the name beside them in the user's language. Needs ImageMagick."""
import pathlib
import re
import subprocess

# In a square of 24, as the launcher's own icons.
GLOBE = "M12 3A9 9 0 1 0 12 21A9 9 0 1 0 12 3ZM3 12H21M12 3C7 8 7 16 12 21M12 3C17 8 17 16 12 21"
HANDHELD = ("M7 2H17A2 2 0 0 1 19 4V18A4 4 0 0 1 15 22H7A2 2 0 0 1 5 20V4A2 2 0 0 1 7 2ZM8 5H16V11H8Z"
            "M8 16H12M10 14V18M14.6 17.4V17.5M16.4 14.9V15")
PAD = ("M8 6H16C19 6 20.5 8 21.3 12L22 16C22.4 19 19.6 20 18 18L15.8 15.5H8.2L6 18C4.4 20 1.6 19 2 16L2.7 12C3.5 8 5 6 8 6Z"
       "M7 10.7H10M8.5 9.2V12.2M15 11.9V12M17 9.9V10")
NOTE = "M6 2H14L19 7V20A2 2 0 0 1 17 22H6A2 2 0 0 1 4 20V4A2 2 0 0 1 6 2ZM14 2V7H19M8 12H15M8 16H13"
PLUGINS = {"browser": ("#4AA3F5", "#123A66", GLOBE), "emulators": ("#9B7BFF", "#35206E", HANDHELD),
           "controllers": ("#43C46B", "#12512A", PAD), "notepad": ("#F0A848", "#6B3F0E", NOTE)}


def scaled(path, by):
    """The path that much larger: curves drawn small and then enlarged show their corners."""
    out = []
    for command, values in re.findall(r"([A-Z])([^A-Z]*)", path):
        numbers = [float(value) for value in values.split()]
        for i, number in enumerate(numbers):
            if command != "A" or i not in (2, 3, 4):  # an arc's turn and its two choices
                numbers[i] = number * by
        out.append(command + " ".join(f"{number:g}" for number in numbers))
    return "".join(out)


def draw(file, width, height, across, down, side, top, bottom, icon):
    """The icon's middle is at across and down. Drawn at twice the size, and then halved."""
    subprocess.run(["magick", "-size", f"{2 * width}x{2 * height}", f"gradient:{top}-{bottom}", "-fill", "none", "-stroke", "white",
                    "-draw", f"translate {2 * across - side},{2 * down - side} stroke-linecap round stroke-linejoin round "
                    f"stroke-width {side / 10} path '{scaled(icon, side / 12)}'",
                    "-resize", f"{width}x{height}", "-depth", "8", "-strip", f"PNG24:{file}"], check=True)


for name, (top, bottom, icon) in PLUGINS.items():
    assets = pathlib.Path(__file__).resolve().parents[2] / name / "assets"
    assets.mkdir(exist_ok=True)
    draw(assets / "cover.png", 384, 512, 192, 256, 200, top, bottom, icon)
    draw(assets / "background.png", 1280, 720, 960, 330, 300, top, bottom, icon)
