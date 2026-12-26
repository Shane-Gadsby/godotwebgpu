#!/usr/bin/env python3
# Compares each mode's Compatibility pictures (native, and WebGL 2 if given) with Forward+'s, cell by cell (160x120).
#   check.py <shots dir> <mode>... [webgl]
import sys

from PIL import Image, ImageChops

# A cell passes when at most this share of its pixels differs from Forward+ by more than LEVEL of 255 in a channel: what is
# left is edges (rasterization and filtering at a soft edge).
LEVEL = 6
SHARE = 0.01

shots = sys.argv[1]
modes = [m for m in sys.argv[2:] if m != "webgl"]
others = ["gl_compatibility"] + (["webgl"] if "webgl" in sys.argv[2:] else [])
failed = 0
for mode in modes:
    reference = Image.open(f"{shots}/forward_plus-{mode}.png").convert("RGB")
    for other in others:
        image = Image.open(f"{shots}/{other}-{mode}.png").convert("RGB")
        r, g, b = ImageChops.difference(reference, image).split()
        worst = ImageChops.lighter(ImageChops.lighter(r, g), b).point(lambda v: 255 if v > LEVEL else 0)
        bad = []
        most = 0.0
        for cell in range(16):
            x, y = cell % 4 * 160, cell // 4 * 120
            share = worst.crop((x, y, x + 160, y + 120)).histogram()[255] / (160 * 120)
            most = max(most, share)
            if share > SHARE:
                bad.append(f"{cell}:{share:.1%}")
        print(
            f"{'FAIL' if bad else 'ok  '} {mode} {other}: worst cell {most:.2%}"
            + (f" (cells {' '.join(bad)})" if bad else "")
        )
        failed += bool(bad)
sys.exit(1 if failed else 0)
