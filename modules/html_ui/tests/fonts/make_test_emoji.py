#!/usr/bin/env python3
"""Builds TestEmoji.ttf, the tiny COLR colour font the emoji tests use instead of a system emoji font.

Every emoji code point is a 1250 unit wide glyph made of two coloured layers (a red square and a yellow circle, so a glyph is
visibly colour and visibly this font's); the glue characters (ZWJ, VS16, keycap, tag characters, modifiers) are empty glyphs.
Needs fontTools:  python3 -m venv v && v/bin/pip install fonttools && v/bin/python make_test_emoji.py
The font is CC0: it is a handful of rectangles.
"""

import sys

from fontTools.colorLib.builder import buildCOLR, buildCPAL
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

EMOJI = [
    0x1F3F9,
    0x1F6E1,
    0x2764,
    0x1F600,
    0x1F44D,
    0x1F468,
    0x1F469,
    0x1F466,
    0x1F1E6,
    0x1F1FA,
    0x1F1EF,
    0x1F1F5,
    0x1F3F4,
    0x2694,
    0x263A,
    0x2600,
    0x1F52E,
    0x1F3F3,
    0x1F308,
    0x23F0,
    0x0031,
    0x0023,
    0x00A9,
]
GLUE = [0x200D, 0xFE0F, 0xFE0E, 0x20E3, 0x1F3FB, 0x1F3FD, 0x1F3FF] + list(range(0xE0061, 0xE007B)) + [0xE007F]
ADV = 1250


def rect(x0, y0, x1, y1):
    pen = TTGlyphPen(None)
    pen.moveTo((x0, y0))
    pen.lineTo((x0, y1))
    pen.lineTo((x1, y1))
    pen.lineTo((x1, y0))
    pen.closePath()
    return pen.glyph()


def diamond(cx, cy, r):
    pen = TTGlyphPen(None)
    pen.moveTo((cx - r, cy))
    pen.lineTo((cx, cy + r))
    pen.lineTo((cx + r, cy))
    pen.lineTo((cx, cy - r))
    pen.closePath()
    return pen.glyph()


names = [".notdef"]
cmap = {}
glyphs = {".notdef": rect(100, 0, 900, 800)}
metrics = {".notdef": (1000, 100)}
colr = {}
for cp in EMOJI:
    base = f"emoji_{cp:X}"
    sq, dm = base + ".sq", base + ".dm"
    names += [base, sq, dm]
    cmap[cp] = base
    glyphs[base] = rect(60, -100, 1190, 900)  # what a renderer without colour support draws
    glyphs[sq] = rect(60, -100, 1190, 900)
    glyphs[dm] = diamond(625, 400, 420)
    metrics[base] = (ADV, 60)
    metrics[sq] = (ADV, 60)
    metrics[dm] = (ADV, 200)
    colr[base] = [(sq, 0), (dm, 1)]
for cp in GLUE:
    g = f"glue_{cp:X}"
    names.append(g)
    cmap[cp] = g
    glyphs[g] = TTGlyphPen(None).glyph()
    metrics[g] = (0, 0)

fb = FontBuilder(1000, isTTF=True)
fb.setupGlyphOrder(names)
fb.setupCharacterMap(cmap)
fb.setupGlyf(glyphs)
fb.setupHorizontalMetrics(metrics)
fb.setupHorizontalHeader(ascent=950, descent=-250)
fb.setupNameTable({"familyName": "TestEmoji", "styleName": "Regular"})
fb.setupOS2(sTypoAscender=950, sTypoDescender=-250, usWinAscent=950, usWinDescent=250)
fb.setupPost()
fb.font["COLR"] = buildCOLR(colr, version=0)
fb.font["CPAL"] = buildCPAL([[(0.85, 0.1, 0.1, 1.0), (1.0, 0.85, 0.1, 1.0)]])
fb.save(sys.argv[1] if len(sys.argv) > 1 else "TestEmoji.ttf")
