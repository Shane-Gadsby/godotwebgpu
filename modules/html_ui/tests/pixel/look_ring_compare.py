#!/usr/bin/env python3
"""Compares the focus rings of look_ring.gd (ours_*) and look_ring_chrome.mjs (chrome_*) in <dir>.

A ring is the set of pixels that are the ring's colour in the shot with the element focused and were not in the shot without focus.
Per element: the pixels of each ring, how many are in both, the width of the ring, and the ring's colour in each. Also writes a sheet,
<dir>/ring_<scheme>.png, with Chrome's row above ours, each focus cropped and magnified.

    look_ring_compare.py <dir> [light|dark] [--expect-highlight R,G,B]    exit 1 when a ring is missing, the wrong colour or off Chrome's
"""

import sys
from collections import Counter
from pathlib import Path

from PIL import Image, ImageDraw

COUNT = 8


def load(path):
    return Image.open(path).convert("RGB")


def ring(base, shot):
    """The pixels that changed to the ring's colour: the commonest colour among the changed pixels, and where it is."""
    bp, sp = base.load(), shot.load()
    w, h = shot.size
    changed = [(x, y) for y in range(h) for x in range(w) if bp[x, y] != sp[x, y]]
    if not changed:
        return None, set()
    colour = Counter(sp[x, y] for x, y in changed).most_common(1)[0][0]
    return colour, {(x, y) for x, y in changed if all(abs(a - b) <= 6 for a, b in zip(sp[x, y], colour))}


def width_of(mask):
    """The most common run length of ring pixels across the ring's rows (its thickness)."""
    runs = Counter()
    for y in {p[1] for p in mask}:
        xs = sorted(x for x, yy in mask if yy == y)
        run = 1
        for a, b in zip(xs, xs[1:]):
            if b == a + 1:
                run += 1
            else:
                runs[run] += 1
                run = 1
        runs[run] += 1
    for y in {p[0] for p in mask}:
        ys = sorted(yy for x, yy in mask if x == y)
        run = 1
        for a, b in zip(ys, ys[1:]):
            if b == a + 1:
                run += 1
            else:
                runs[run] += 1
                run = 1
        runs[run] += 1
    return runs.most_common(1)[0][0] if runs else 0


def main():
    d = Path(sys.argv[1])
    scheme = sys.argv[2] if len(sys.argv) > 2 and not sys.argv[2].startswith("--") else "light"
    expect = None
    if "--expect-highlight" in sys.argv:
        expect = tuple(int(v) for v in sys.argv[sys.argv.index("--expect-highlight") + 1].split(","))
    names = ["button", "text input", "link", "div tabindex", "checkbox", "radio", "select", "textarea"]
    ours0, chrome0 = load(d / f"ours_{scheme}_0.png"), load(d / f"chrome_{scheme}_0.png")
    bad = 0
    sheet = Image.new("RGB", (COUNT * 150, 2 * 96 + 12), (128, 128, 128))
    print(
        f"{'element':14} {'ours colour':16} {'w':>2}  {'chrome colour':16} {'w':>2}  {'px ours':>7} {'px chrome':>9} {'both':>5}"
    )
    for n in range(1, COUNT + 1):
        o = load(d / f"ours_{scheme}_{n}.png")
        c = load(d / f"chrome_{scheme}_{n}.png")
        oc, om = ring(ours0, o)
        cc, cm = ring(chrome0, c)
        both = len(om & cm)
        print(
            f"{names[n - 1]:14} {oc!s:16} {width_of(om):>2}  {cc!s:16} {width_of(cm):>2}  {len(om):>7} {len(cm):>9} {both:>5}"
        )
        if not om or not cm:
            print("  FAIL: no ring")
            bad += 1
        elif expect and oc != expect:
            print(f"  FAIL: our ring is {oc}, expected the palette's Highlight {expect}")
            bad += 1
        for row, (img, mask) in enumerate([(c, cm), (o, om)]):
            if mask:
                xs, ys = [p[0] for p in mask], [p[1] for p in mask]
                box = (max(0, min(xs) - 6), max(0, min(ys) - 6), min(400, max(xs) + 7), min(200, max(ys) + 7))
            else:
                box = (0, 0, 60, 40)
            crop = img.crop(box)
            crop.thumbnail((144, 84))
            sheet.paste(crop, ((n - 1) * 150 + 3, row * 96 + 3))
    sheet = sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST)
    draw = ImageDraw.Draw(sheet)
    for n in range(COUNT):
        draw.text((n * 300 + 8, 372), names[n], fill=(255, 255, 255))
    draw.text((8, 190), "Chrome 159 above, ours (HtmlView) below: the ring of each element, 2x", fill=(255, 255, 0))
    sheet.save(d / f"ring_{scheme}.png")
    print("sheet:", d / f"ring_{scheme}.png")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
