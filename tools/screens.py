#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Puts a console's pictures in the READMEs and the site, with what isn't ours to show hidden.

    tools/screens.py <folder>

The folder has en/ and pt-BR/, each with a picture of 1920 x 1080 for each name below, as a test build's SITE SHOT makes
them (shot.tga). Needs ImageMagick.
"""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FONT = ROOT / "assets/fonts/RedHatText-SemiBold.ttf"

# What's blurred, in 1280 x 720: covers and names of commercial games. None, as long as only free ones are on the screen: a test
# build's own folder, with a dev-root, shows nothing else.
BLURRED = {}
# What's written over before, so nothing of it is left under the blur: the owner's picture and name. Addresses and passwords are
# hidden by the launcher itself, with Hide private data.
REPLACED = {"menu": [(66, 42, 146, 122, ""), (152, 62, 300, 102, "Player")]}
# Those with wide gradients, which 256 colors would show in bands.
FULL_COLOR = {"home", "menu", "showcase", "mosaic", "saves"}
# The site's pages for what goes with the launcher, each with the screen that shows it.
PAGES = {"controllers": "pad-test", "assistants": "network", "emulators": "showcase"}


def hide(name):
    """What ImageMagick does to hide it."""
    steps = []
    for left, top, right, bottom, text in REPLACED.get(name, []):
        # In the color beside it, with something else written there.
        steps += ["-fill", f"%[pixel:p{{{right + 2},{bottom + 2}}}]", "-draw", f"rectangle {left},{top} {right},{bottom}", "-fill", "#9a9a9a"]
        if text:
            steps += ["-font", str(FONT), "-pointsize", str((bottom - top) * 0.6), "-annotate", f"+{left}+{bottom - (bottom - top) * 0.28:.0f}", text]
        else:
            steps += ["-draw", f"roundrectangle {left + 2},{top + 2} {right - 2},{bottom - 2} 42,42"]
    for left, top, right, bottom in [box[:4] for box in REPLACED.get(name, [])] + BLURRED.get(name, []):
        steps += ["-region", f"{right - left}x{bottom - top}+{left}+{top}", "-virtual-pixel", "edge", "-blur", "0x5" if name in REPLACED else "0x13", "+region"]
    return steps


def place(job):
    source, language = job
    name = source.stem
    made = ["magick", str(source), "-alpha", "off", "-resize", "1280x720!", *hide(name), "-strip"]
    folder = ROOT / "docs/screens" / ("" if language == "en" else language)
    outputs = [[*made, *([] if name in FULL_COLOR else ["-colors", "256"]), f"{'PNG24' if name in FULL_COLOR else 'PNG8'}:{folder / name}.png"]]
    outputs += [[*made, "-quality", "88", ROOT / f"site/public/plugins/{language}/{page}.webp"] for page, shown in PAGES.items() if shown == name]
    for output in outputs:
        subprocess.run(output, check=True)


if __name__ == "__main__":
    shots = [(source, language) for language in ("en", "pt-BR") for source in sorted((Path(sys.argv[1]) / language).glob("*.tga"))]
    with ThreadPoolExecutor(os.cpu_count() // 2 or 1) as pool:
        list(pool.map(place, shots))
    print(f"{len(shots)} pictures")
