#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes assets/fonts/Logos.ttf, where each logo is a letter: make_logos.py bitcoin.svg pix.svg paypal.svg
They're from Simple Icons (CC0), a single path of 24 by 24 each, and go from A on in this order, as
ImGui keeps a table up to the highest letter drawn. Needs fonttools."""
import pathlib
import sys
import xml.etree.ElementTree as ET

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.svgLib.path import parse_path

SIZE, FIRST = 1000, ord("A")
files = [pathlib.Path(name) for name in sys.argv[1:]]
glyphs = {".notdef": TTGlyphPen(None).glyph()}
for file in files:
    pen = TTGlyphPen(None)
    path = ET.parse(file).getroot().find("{http://www.w3.org/2000/svg}path").get("d")
    parse_path(path, TransformPen(Cu2QuPen(pen, 1.0), (SIZE / 24, 0, 0, -SIZE / 24, 0, SIZE)))
    glyphs[file.stem] = pen.glyph()
font = FontBuilder(SIZE, isTTF=True)
font.setupGlyphOrder(list(glyphs))
font.setupCharacterMap({FIRST + i: file.stem for i, file in enumerate(files)})
font.setupGlyf(glyphs)
font.setupHorizontalMetrics({name: (SIZE, 0) for name in glyphs})
# As high as its line, so that it's in the middle of the text beside it.
font.setupHorizontalHeader(ascent=SIZE, descent=0)
font.setupNameTable({"familyName": "Xtreme360 Logos", "styleName": "Regular"})
font.setupOS2(sTypoAscender=SIZE, sTypoDescender=0, usWinAscent=SIZE, usWinDescent=0)
font.setupPost(keepGlyphNames=False)
font.save(pathlib.Path(__file__).resolve().parent.parent / "assets/fonts/Logos.ttf")
