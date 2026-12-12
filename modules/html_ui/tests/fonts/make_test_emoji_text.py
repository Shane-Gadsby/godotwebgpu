#!/usr/bin/env python3
"""Builds TestEmojiText.ttf, a text face (no colour layers) with a glyph for U+1F600 and U+2764: what DejaVu Sans is next to
the emoji of Noto Color Emoji, for the test that a family's own glyph for an emoji is drawn, as Chrome does. The glyphs are
700 units wide (TestEmoji.ttf's are 1250), so the width says which face drew them.
Builds on make_test_emoji.py's tools; same fontTools needs.

(make_test_emoji.py's text:) Builds TestEmoji.ttf, the tiny COLR colour font the emoji tests use instead of a system emoji font.

Every emoji code point is a 1250 unit wide glyph made of two coloured layers (a red square and a yellow circle, so a glyph is
visibly colour and visibly this font's); the glue characters (ZWJ, VS16, keycap, tag characters, modifiers) are empty glyphs.
Needs fontTools:  python3 -m venv v && v/bin/pip install fonttools && v/bin/python make_test_emoji.py
The font is CC0: it is a handful of rectangles.
"""
import sys
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.colorLib.builder import buildCOLR, buildCPAL

EMOJI = [0x2764, 0x1F600]
GLUE = [0x200D, 0xFE0F, 0x1F3FD]
ADV = 700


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
    base = "emoji_%X" % cp
    sq, dm = base + ".sq", base + ".dm"
    names += [base]
    cmap[cp] = base
    glyphs[base] = rect(60, -100, 640, 900)
    metrics[base] = (ADV, 60)
for cp in GLUE:
    g = "glue_%X" % cp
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
fb.setupNameTable({"familyName": "TestEmojiText", "styleName": "Regular"})
fb.setupOS2(sTypoAscender=950, sTypoDescender=-250, usWinAscent=950, usWinDescent=250)
fb.setupPost()
fb.save(sys.argv[1] if len(sys.argv) > 1 else "TestEmojiText.ttf")
