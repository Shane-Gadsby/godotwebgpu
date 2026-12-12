#!/usr/bin/env python3
"""Builds TestBitmapEmoji.ttf and TestBitmapEmojiTall.ttf, the tiny CBDT colour bitmap fonts the bitmap emoji tests use instead of
a system emoji font.

It has the shape of Noto Color Emoji: one 109 ppem strike whose 136 x 128 bitmaps are 136 px wide (so a renderer that scales the
strike by its width, as Godot does, and one that scales it by its ppem, as Chrome does, draw it at different sizes), ascent 1900,
descent 500 and advance 2550 on 2048 units per em. Each emoji is a coloured disc 120 px across, so a glyph's ink box says which
scale was used. OS/2 xAvgCharWidth is the advance too: FreeType derives a strike's width from it (136 px here), and that width is what Godot scales by. The glue characters (ZWJ, VS16) are empty glyphs. The Tall one has ascent 2200 and descent 700 (strike ascender
117, descender -37), taller than any text face's line, so a line holding its emoji grows (or does not) as in the browser.
Needs fontTools and Pillow:  python3 -m venv v && v/bin/pip install fonttools pillow && v/bin/python make_test_bitmap_emoji.py [dir]
The font is CC0: it is a handful of discs.
"""

import io
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import newTable
from fontTools.ttLib.tables import C_B_D_T_ as cbdt
from fontTools.ttLib.tables import E_B_L_C_ as eblc
from fontTools.ttLib.tables import BitmapGlyphMetrics as bgm
from PIL import Image, ImageDraw

EMOJI = {
    0x1F600: (255, 200, 40),
    0x1F680: (60, 140, 255),
    0x1F6E1: (220, 60, 60),
    0x1F3F9: (60, 190, 90),
    0x2764: (230, 50, 130),
}
GLUE = [0x200D, 0xFE0F]
UPM, ADV, W, H, PPEM = 2048, 2550, 136, 128, 109


def build(out, family, asc, desc, ppem_asc, ppem_desc):
    names = [".notdef", "space"]
    cmap = {0x20: "space"}
    for cp in EMOJI:
        n = f"u{cp:X}"
        names.append(n)
        cmap[cp] = n
    for cp in GLUE:
        n = f"u{cp:X}"
        names.append(n)
        cmap[cp] = n
    fb = FontBuilder(UPM, isTTF=True)
    fb.setupGlyphOrder(names)
    fb.setupCharacterMap(cmap)
    empty = TTGlyphPen(None).glyph()
    fb.setupGlyf({n: empty for n in names})
    fb.setupHorizontalMetrics({
        n: (0 if n in ("u200D", "uFE0F") else (1000 if n in (".notdef", "space") else ADV), 0) for n in names
    })
    fb.setupHorizontalHeader(ascent=asc, descent=-desc)
    fb.setupNameTable({"familyName": family, "styleName": "Regular"})
    fb.setupOS2(
        xAvgCharWidth=ADV, sTypoAscender=asc, sTypoDescender=-desc, usWinAscent=asc, usWinDescent=desc, sTypoLineGap=0
    )
    fb.setupPost()
    font = fb.font
    for n in ("u200D", "uFE0F"):
        font["hmtx"].metrics[n] = (0, 0)

    def png(rgb):
        im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        ImageDraw.Draw(im).ellipse((8, 4, 128, 124), fill=rgb + (255,))
        b = io.BytesIO()
        im.save(b, "PNG", optimize=True)
        return b.getvalue()

    glyphs = {}
    for cp, rgb in EMOJI.items():
        m = bgm.SmallGlyphMetrics()
        m.height, m.width, m.BearingX, m.BearingY, m.Advance = H, W, 0, 101, W
        g = cbdt.cbdt_bitmap_format_17(b"", font)
        g.metrics = m
        g.imageData = png(rgb)
        glyphs[f"u{cp:X}"] = g

    # The indices are glyph ids: all emoji glyphs are consecutive from 2.
    ids = [font.getGlyphID(f"u{cp:X}") for cp in EMOJI]
    sub = eblc.eblc_index_sub_table_1(b"", font)
    sub.indexFormat, sub.imageFormat, sub.imageDataOffset = 1, 17, 4
    sub.firstGlyphIndex, sub.lastGlyphIndex = min(ids), max(ids)
    sub.names = [font.getGlyphName(i) for i in range(min(ids), max(ids) + 1)]
    assert ids == list(range(min(ids), max(ids) + 1))
    # locations are computed when compiling from the data sizes
    size = eblc.BitmapSizeTable()
    size.ppemX = size.ppemY = PPEM
    size.bitDepth, size.flags, size.colorRef = 32, 1, 0
    for attr, asc, desc in (("hori", ppem_asc, -ppem_desc), ("vert", 0, 0)):
        lm = eblc.SbitLineMetrics()
        for k in (
            "ascender",
            "descender",
            "widthMax",
            "caretSlopeNumerator",
            "caretSlopeDenominator",
            "caretOffset",
            "minOriginSB",
            "minAdvanceSB",
            "maxBeforeBL",
            "minAfterBL",
            "pad1",
            "pad2",
        ):
            setattr(lm, k, 0)
        lm.ascender, lm.descender, lm.widthMax = asc, desc, W
        lm.caretSlopeNumerator = 1 if attr == "hori" else 0
        setattr(size, attr, lm)
    size.startGlyphIndex, size.endGlyphIndex = min(ids), max(ids)
    strike = eblc.Strike()
    strike.bitmapSizeTable = size
    strike.indexSubTables = [sub]
    CBLC = newTable("CBLC")
    CBLC.version, CBLC.strikes = 3.0, [strike]
    CBDT = newTable("CBDT")
    CBDT.version, CBDT.strikeData = 3.0, [glyphs]
    font["CBLC"], font["CBDT"] = CBLC, CBDT
    font.save(out)
    print(out)


if __name__ == "__main__":
    d = sys.argv[1] if len(sys.argv) > 1 else "."
    build(d + "/TestBitmapEmoji.ttf", "Test Bitmap Emoji", 1900, 500, 101, 27)
    build(d + "/TestBitmapEmojiTall.ttf", "Test Bitmap Emoji Tall", 2200, 700, 117, 37)
