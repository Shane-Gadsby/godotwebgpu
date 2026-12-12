#!/usr/bin/env python3
"""Where the text sits in each button: the vertical offset of the ink's centre of mass from the box's centre, for the native Buttons,
the HtmlView's <button>s and Chrome's. Usage: measure.py <godot.png> <chrome.png> <godot rects json> <chrome rects json>.
Fails (exit 1) when a button's text (one without descenders) is more than 0.5 px from the middle, or HtmlView and Chrome differ by more than 0.35 px, or the
native Button and the HTML one differ by more than 0.5 px. Prints one line per button."""

import json
import sys

from PIL import Image


def offset(im, rect):
    _, x, y, w, h = rect
    x0, y0, x1, y1 = round(x), round(y), round(x + w), round(y + h)
    bg = im.getpixel(((x0 + x1) // 2, y0 + 3))
    rows, total = [], 0
    for yy in range(y0 + 3, y1 - 3):
        s = sum(max(abs(a - b) for a, b in zip(im.getpixel((xx, yy)), bg)) for xx in range(x0 + 8, x1 - 8))
        rows.append(s)
        total += s
    centre = sum((y0 + 3 + i) * s for i, s in enumerate(rows)) / total
    return centre - (y0 + (y1 - y0) / 2)


def main():
    godot = Image.open(sys.argv[1]).convert("RGB")
    chrome = Image.open(sys.argv[2]).convert("RGB")
    rects = json.loads(sys.argv[3])
    rects.update(json.loads(sys.argv[4]))
    failed = 0
    for i, name in enumerate(n[0] for n in rects["native"]):
        n = offset(godot, rects["native"][i])
        h = offset(godot, rects["html"][i])
        c = offset(chrome, rects["chrome"][i])
        # A descender (the g of Danger) pulls the ink's centre down: only the relative checks apply to such a text.
        absolute = not any(ch in name for ch in "gjpqy")
        bad = (absolute and (abs(n) > 0.5 or abs(h) > 0.5 or abs(c) > 0.5)) or abs(h - c) > 0.35 or abs(n - h) > 0.5
        failed += bad
        print(
            "{} {:<9} native {:+.2f}  html {:+.2f}  chrome {:+.2f}  (box {:.0f}/{:.0f}/{:.0f} px high)".format(
                "FAIL" if bad else "PASS",
                name,
                n,
                h,
                c,
                rects["native"][i][4],
                rects["html"][i][4],
                rects["chrome"][i][4],
            )
        )
    print(f"DONE {failed}")
    return 1 if failed else 0


sys.exit(main())
