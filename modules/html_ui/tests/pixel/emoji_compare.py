#!/usr/bin/env python3
"""Emoji and symbol sheet, ours against Chrome (task 244): results/look/emoji_sheet_chrome.png and emoji_sheet_ours.png.

The two draw the same system fonts, and since task 255 HtmlView sizes a colour bitmap emoji as Chrome does (by the strike's ppem, not
its width, which Controls still do and is about 0.8 of that), but the rasterisers differ, so pixels cannot be compared one to one.
Per glyph cell of the grid rows this compares what must be the same:

  - the cell is there (the same number of glyphs in the row: a sequence drawn as pieces, or a missing glyph, changes it),
  - it is drawn in colour in both or in neither (a monochrome glyph where Chrome has colour emoji, or the reverse, fails),
  - it is not a hex box (a box has a frame: ink along all four edges of its bounding box and a high share of ink pixels),
  - its shape matches Chrome's after both are scaled to one size (IoU of the ink masks; mono glyphs come from the same font and
    match closely, colour emoji at a loose tolerance for the scaling and the resampling),
  - its height is within 10% of Chrome's (colour bitmap emoji too since task 255; 12% for monochrome glyphs).

  python3 emoji_compare.py [--ours results/look/emoji_sheet_ours.png] [--chrome ...] [--verbose]    exit 1 when a cell fails
"""

import argparse
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
BG = np.array([0x14, 0x1A, 0x2B])
ROW_H = 41
LABEL_W = 168
# The grid rows of look/emoji_sheet.html (the sentence rows, 9 and 10, hold text and are skipped).
GRID_ROWS = {
    0: "text default",
    1: "emoji default",
    2: "VS16",
    3: "VS15",
    4: "ZWJ",
    5: "skin tones",
    6: "flags",
    7: "keycaps",
    10: "symbols",
}


# Glyphs Chrome and we draw from different system fonts (both have the character; Chrome's fallback order differs from
# fontconfig's pick by the text server): only the colour class and the hex box are checked for them.
DIFFERENT_FONT = {(0, 4): "U+263A", (10, 3): "U+2660"}


def load(path):
    return np.array(Image.open(path).convert("RGB")).astype(int)


def cells(img, row):
    """The ink bounding boxes of a row's glyphs: runs of columns with ink, separated by 6 empty columns or more."""
    y0, y1 = row * ROW_H + 3, row * ROW_H + ROW_H - 3
    ink = np.abs(img[y0:y1, LABEL_W:] - BG).sum(axis=2) > 60
    cols = ink.any(axis=0)
    out, start, gap = [], None, 0
    for x, on in enumerate(list(cols) + [False] * 8):
        if on:
            if start is None:
                start = x
            gap = 0
        elif start is not None:
            gap += 1
            if gap >= 6:
                end = x - gap + 1
                sub = ink[:, start:end]
                ys = np.where(sub.any(axis=1))[0]
                out.append((start + LABEL_W, y0 + ys.min(), end + LABEL_W, y0 + ys.max() + 1))
                start = None
    return out


def crop(img, box):
    x0, y0, x1, y1 = box
    return img[y0:y1, x0:x1]


def colourful(c, solid=330):
    """The share of solid ink that is saturated. Chrome's text has LCD fringes (saturated edge pixels of a white glyph); the
    solid core of a monochrome glyph is not saturated, a colour emoji's is. `solid` is how far from the background a pixel must
    be to count: our own text is grey scale, so for it a low value is safe, and a dark flag (the Australian one: mostly dark blue)
    has hardly a pixel above the default."""
    mx, mn = c.max(axis=2), c.min(axis=2)
    ink = np.abs(c - BG).sum(axis=2) > solid
    if not ink.any():
        return 0.0
    return float(((mx - mn)[ink] > 80).mean())


def is_tofu(c):
    """A hex box: a one or two pixel frame around the bounding box with the code point's digits in it, so ink on all four edges
    and an almost empty ring just inside the frame (a flag or a keycap is solid there)."""
    ink = np.abs(c - BG).sum(axis=2) > 120
    h, w = ink.shape
    if h < 12 or w < 12:
        return False
    edges = [ink[:2].mean(), ink[-2:].mean(), ink[:, :2].mean(), ink[:, -2:].mean()]
    ring = np.concatenate([
        ink[3:5, 3:-3].ravel(),
        ink[-5:-3, 3:-3].ravel(),
        ink[3:-3, 3:5].ravel(),
        ink[3:-3, -5:-3].ravel(),
    ])
    return min(edges) > 0.6 and ring.mean() < 0.45


def mask(c, size=40):
    ink = (np.abs(c - BG).sum(axis=2) > 60).astype(np.float32)
    im = Image.fromarray((ink * 255).astype(np.uint8)).resize((size, size), Image.BILINEAR)
    return np.array(im) > 90


def iou(a, b):
    return float((a & b).sum() / max(1, (a | b).sum()))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ours", default=os.path.join(HERE, "results/look/emoji_sheet_ours.png"))
    ap.add_argument("--chrome", default=os.path.join(HERE, "results/look/emoji_sheet_chrome.png"))
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()
    ours, chrome = load(args.ours), load(args.chrome)
    fails, total = 0, 0
    for row, name in GRID_ROWS.items():
        a, b = cells(ours, row), cells(chrome, row)
        total += 1
        if len(a) != len(b):
            print(f"FAIL row {row} {name}: {len(a)} glyphs, Chrome {len(b)}")
            fails += 1
            continue
        for i, (ba, bb) in enumerate(zip(a, b)):
            total += 1
            ca, cb = crop(ours, ba), crop(chrome, bb)
            va, vb = colourful(ca), colourful(cb)
            colb = vb >= 0.45
            problems = []
            # Chrome's LCD fringes give a monochrome glyph up to 0.25, a colour emoji is 0.45 and up (a grey emoji such as the
            # copyright sign is not told from its text form by this: its shape is).
            if max(va, vb) >= 0.45 and min(va, vb) < 0.15:
                # (A dark colour emoji has few solid pixels: ours is counted again with a lower bar, see colourful().)
                if not (vb > va and colourful(ca, 120) >= 0.45):
                    problems.append(
                        "colour in Chrome, monochrome here" if vb > va else "monochrome in Chrome, colour here"
                    )
            if is_tofu(ca) and not is_tofu(cb):
                problems.append("hex box")
            if (row, i) in DIFFERENT_FONT:
                if problems:
                    fails += 1
                    print(f"FAIL row {row} {name} glyph {i}: " + "; ".join(problems))
                continue
            _wa, ha = ba[2] - ba[0], ba[3] - ba[1]
            _wb, hb = bb[2] - bb[0], bb[3] - bb[1]
            ratio = ha / max(1, hb)
            # Both come out at 1 (task 255 sized colour bitmap emoji as Chrome does: they were 0.8). The measured spread is the ink box's
            # pixel rounding: 0.92 to 1.04 for monochrome glyphs, 0.93 to 1.00 for colour emoji.
            lo, hi = (0.90, 1.10) if colb else (0.88, 1.12)
            if not lo <= ratio <= hi:
                problems.append(f"height ratio {ratio:.2f} outside {lo}..{hi}")
            m = iou(mask(ca), mask(cb))
            need = 0.55 if colb else 0.7
            if m < need:
                problems.append(f"shape IoU {m:.2f} < {need}")
            if problems:
                fails += 1
                print(f"FAIL row {row} {name} glyph {i}: " + "; ".join(problems))
            elif args.verbose:
                print(
                    f"ok   row {row} {name} glyph {i}: {'colour' if colb else 'mono'}, height ratio {ratio:.2f}, IoU {m:.2f}"
                )
    print(f"emoji_compare: {total - fails}/{total} checks passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
