#!/usr/bin/env python3
"""Pixel difference of two screenshots: compare.py a.png b.png [--tol N]. Prints differing pixels over the tolerance and the largest channel difference."""

import sys

from PIL import Image, ImageChops

a, b = Image.open(sys.argv[1]).convert("RGB"), Image.open(sys.argv[2]).convert("RGB")
tol = int(sys.argv[sys.argv.index("--tol") + 1]) if "--tol" in sys.argv else 0
if a.size != b.size:
    print(f"size differs {a.size} {b.size}")
    sys.exit(2)
mask = (
    [int(v) for v in sys.argv[sys.argv.index("--mask") + 1].split(",")] if "--mask" in sys.argv else None
)  # x,y,w,h left out (the ramp's fps label)
if mask:
    x, y, w, h = mask
    for im in (a, b):
        im.paste((0, 0, 0), (x, y, x + w, y + h))
d = ImageChops.difference(a, b)
px = list(d.getdata())
bad = sum(1 for p in px if max(p) > tol)
mx = max(max(p) for p in px)
print(f"{bad} of {len(px)} pixels differ by more than {tol} (largest channel difference {mx})")
sys.exit(1 if bad else 0)
