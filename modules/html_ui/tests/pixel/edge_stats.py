#!/usr/bin/env python3
"""Edge statistics of HtmlView against Chrome, signed (task 340): for each fixture, the pixels where the two pictures differ, how many
are darker or lighter in HtmlView than in Chrome (by more than `--channel`, default 24, in any channel), and the signed extra ink:
the sum over the picture of (distance of HtmlView's pixel from the backdrop colour) - (the same for Chrome's), in units of the
fixture's full contrast, i.e. roughly how many pixels' worth of extra coverage HtmlView paints at the edges (positive: heavier).

    python3 edge_stats.py [--region x0,y0,x1,y1] [fixture ...]     (needs results/chrome and results/godot from run.sh)"""

import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))


def load(path):
    img = Image.open(path).convert("RGBA")
    bg = Image.new("RGBA", img.size, (255, 255, 255, 255))
    return np.asarray(Image.alpha_composite(bg, img).convert("RGB"), dtype=np.float64)


def lum(a):
    return a @ np.array([0.299, 0.587, 0.114])


def stats(c, g):
    backdrop = c[0, 0]  # the corner is always page backdrop in these fixtures
    d = np.abs(c - g).max(axis=2)
    ink_c = np.abs(c - backdrop).sum(axis=2)
    ink_g = np.abs(g - backdrop).sum(axis=2)
    contrast = max(float(ink_c.max()), 1.0)
    dl = lum(g) - lum(c)
    big = d > 24
    return {
        "differ": int((d > 4).sum()),
        "off24": int(big.sum()),
        "darker": int((big & (dl < 0)).sum()),
        "lighter": int((big & (dl > 0)).sum()),
        "extra_ink_px": float((ink_g - ink_c).sum() / contrast),
        "mean": float(np.abs(c - g).mean()),
        "worst": int(d.max()),
    }


def main(argv):
    region = None
    names = []
    i = 0
    while i < len(argv):
        if argv[i] == "--region":
            i += 1
            region = [int(v) for v in argv[i].split(",")]
        else:
            names.append(argv[i].removesuffix(".html"))
        i += 1
    if not names:
        names = sorted(n[:-5] for n in os.listdir(os.path.join(HERE, "fixtures")) if n.startswith("rounded_"))
    print(
        f"{'fixture':<24} {'differ':>7} {'off24':>6} {'darker':>7} {'lighter':>7} {'extra_ink':>10} {'mean':>6} {'worst':>5}"
    )
    for n in names:
        c = load(os.path.join(HERE, "results", "chrome", n + ".png"))
        g = load(os.path.join(HERE, "results", "godot", n + ".png"))
        if region:
            x0, y0, x1, y1 = region
            c, g = c[y0:y1, x0:x1], g[y0:y1, x0:x1]
        s = stats(c, g)
        print(
            f"{n:<24} {s['differ']:>7} {s['off24']:>6} {s['darker']:>7} {s['lighter']:>7} {s['extra_ink_px']:>10.1f} {s['mean']:>6.3f} {s['worst']:>5}"
        )


if __name__ == "__main__":
    main(sys.argv[1:])
