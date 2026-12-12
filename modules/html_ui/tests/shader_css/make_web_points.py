"""Writes web/web_points.json: for each fixture, where the golden is flat (a 5x5 neighbourhood within a few levels) and what colour it is.

    python3 make_web_points.py

The web check (web/web_check.gd) renders the same fixtures in a browser (WebGPU or WebGL 2) and compares those points: a shader that
fails to compile there, or compiles into something else, misses them. Points on a flat colour only, so the check does not depend on how a
renderer rounds an edge or a gradient's last bit."""

import json
import os

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
golden = os.path.join(HERE, "golden")
out = {}
for f in sorted(os.listdir(golden)):
    if (
        not f.endswith(".png") or f.endswith("_2x.png") or f.startswith("bg_spotlight")
    ):  # the hover needs a pointer, which the web check does not send
        continue
    a = np.asarray(Image.open(os.path.join(golden, f)).convert("RGB"), dtype=np.int16)
    h, w, _ = a.shape
    flat = []
    for y in range(6, h - 6, 6):
        for x in range(6, w - 6, 6):
            patch = a[y - 1 : y + 2, x - 1 : x + 2]
            if (patch.max(axis=(0, 1)) - patch.min(axis=(0, 1))).max() <= 6:
                flat.append([x, y] + [int(v) for v in a[y, x]])
    page = tuple(a[2, 2])
    shaded = [p for p in flat if tuple(p[2:]) != (int(page[0]), int(page[1]), int(page[2]))]
    plain = [p for p in flat if tuple(p[2:]) == (int(page[0]), int(page[1]), int(page[2]))]
    # An even spread of each, so the points cover the picture; most of them in what the shader drew, a few on the page round it.
    pick = shaded[:: max(1, len(shaded) // 20)][:20] + plain[:: max(1, len(plain) // 4)][:4]
    out[f[:-4]] = pick
    print(f, "shaded", len([p for p in pick if p in shaded]), "page", len([p for p in pick if p in plain]))
with open(os.path.join(HERE, "web", "web_points.json"), "w") as fh:
    json.dump(out, fh, indent=0)
