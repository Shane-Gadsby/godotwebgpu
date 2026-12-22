#!/usr/bin/env python3
"""Builds TestSpikes.otf, the tiny CFF font the MSDF speck tests use (task 581).

Each of A-D is a slab with a very sharp serif tip at its top left: a line runs to the tip at (0, h) and a cubic leaves it a few degrees
under the line, with its first handle sitting ON the tip (a zero length handle, as the CFF outlines of some real display fonts have).
That is the outline that made the MSDF generator put specks of "inside" far outside the glyph: the sign of a pixel that lies level
with the tangent of the tip's edge was picked by rounding noise. E is the same slab with a normal handle (the control: clean before
and after). F and G (task 589) have the same tip with a bar standing some way off to the tip's left, so the glyph's bitmap is wide enough
for the extension of the tip's edge to run across empty ground, where the median stayed near zero (a hairline of partial coverage,
like the one through the bowl of Megrath's 'a'). The font is CC0: it is a few lines and curves.
Needs fontTools:  python3 -m venv v && v/bin/pip install fonttools && v/bin/python make_test_spikes.py
"""

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.t2CharStringPen import T2CharStringPen

# name: (height of the tip, handle drop, zero length first handle)
GLYPHS = {
    "A": (700, 20, True),
    "B": (663, 5, True),
    "C": (600, 13, True),
    "D": (500, 30, True),
    "E": (600, 13, False),
}


# F, G: (height of the tip, handle drop, zero length first handle), plus a bar 500 units left of the tip
FAR_GLYPHS = {
    "F": (600, 5, True),
    "G": (500, 12, True),
}


def glyph(h, drop, degenerate, bar=False):
    p = T2CharStringPen(700, None)
    p.moveTo((600, h))
    p.lineTo((0, h))
    p.curveTo((0, h) if degenerate else (10, h - 1), (70, h - drop), (70, h - 100))
    p.lineTo((70, -100))
    p.curveTo((70, -100 - drop), (0, -200), (0, -200))
    p.lineTo((600, -200))
    p.lineTo((600, h))
    p.closePath()
    if bar:
        p.moveTo((-500, h - 250))
        p.lineTo((-600, h - 250))
        p.lineTo((-600, -200))
        p.lineTo((-500, -200))
        p.closePath()
    return p.getCharString()


names = [".notdef"] + list(GLYPHS) + list(FAR_GLYPHS)
charstrings = {".notdef": glyph(600, 13, False)}
for n, args in GLYPHS.items():
    charstrings[n] = glyph(*args)
for n, args in FAR_GLYPHS.items():
    charstrings[n] = glyph(*args, bar=True)
fb = FontBuilder(1000, isTTF=False)
fb.setupGlyphOrder(names)
fb.setupCharacterMap({ord(n): n for n in list(GLYPHS) + list(FAR_GLYPHS)})
fb.setupCFF("TestSpikes", {"FullName": "TestSpikes"}, charstrings, {})
fb.setupHorizontalMetrics({n: (700, 0) for n in names})
fb.setupHorizontalHeader(ascent=800, descent=-200)
fb.setupNameTable({"familyName": "TestSpikes", "styleName": "Regular"})
fb.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200)
fb.setupPost()
fb.save("TestSpikes.otf")
