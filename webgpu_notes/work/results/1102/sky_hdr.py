"""The Godot procedural sky of the thin-detail scene as a lat-long Radiance .hdr, for Unreal's sky light."""

import math
import sys

import numpy as np


def lin(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


W, H = 512, 256
top = np.array([lin(x) for x in (0.35, 0.42, 0.55)])
hor = np.array([lin(0.62)] * 3)
ground = np.array([lin(x) for x in (0.18, 0.16, 0.14)])
rows = []
for y in range(H):
    el = 0.5 - (y + 0.5) / H  # +0.5 up, -0.5 down, in half turns
    a = abs(el) * 2
    c = (
        hor + (top - hor) * min(1, max(0, 1 - (1 - a) ** (1 / 0.15)))
        if el >= 0
        else hor + (ground - hor) * min(1, max(0, 1 - (1 - a) ** (1 / 0.02)))
    )
    m = max(c)
    f, e = math.frexp(m)
    rgbe = bytes([int(v * f * 256 / m) for v in c] + [e + 128])
    rows.append(rgbe * W)
with open(sys.argv[1], "wb") as fh:
    fh.write(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y %d +X %d\n" % (H, W))
    fh.write(b"".join(rows))
