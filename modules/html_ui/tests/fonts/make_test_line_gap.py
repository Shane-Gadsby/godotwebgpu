#!/usr/bin/env python3
"""Builds TestLineGap.ttf: TestEmoji.ttf with hhea's lineGap set to 250 units (an em is 1000), so that `line-height: normal` has a
leading to add (ascender 950, descender -250: at 16 px 15 + 4 + 4 = 23, against 19 without the gap). Only the table's bytes change
(no tool needed: FreeType does not check the checksums). The font is CC0, as TestEmoji.ttf is."""

import struct
import sys

src = open("TestEmoji.ttf", "rb").read()
data = bytearray(src)
tables = struct.unpack_from(">H", data, 4)[0]
for i in range(tables):
    tag, _, off, length = struct.unpack_from(">4sIII", data, 12 + 16 * i)
    if tag == b"hhea":
        struct.pack_into(">h", data, off + 8, 250)
        break
else:
    sys.exit("no hhea")
open("TestLineGap.ttf", "wb").write(data)
